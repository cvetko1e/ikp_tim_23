/**
 * @file slanje.cpp
 * T_send (K8). Opis toka, sporog klijenta, internih poruka i gašenja je u slanje.h.
 */

#include "slanje.h"

#include "konstante.h"
#include "protokol.h"
#include "soketi.h"

#include <limits.h>
#include <process.h>
#include <stdlib.h>
#include <string.h>

namespace {

/// Najviše poruka iz izlaznog reda u jednom krugu, da bi se baferi praznili i pod opterećenjem.
/// Granica tx_max_b se proverava pri dodavanju, pre slanja u tom krugu. Kako je
/// 1.024 · MAX_PORUKA_B = 36 KB < Konst::TX_MAX_B, brza veza je ne može preći u jednom krugu.
constexpr uint32_t PORUKA_PO_KRUGU = 1024;
static_assert(uint64_t(PORUKA_PO_KRUGU) * MAX_PORUKA_B < Konst::TX_MAX_B,
              "jedan krug ne sme sam da napuni bafer brze veze");

/// Koliko T_send čeka na izlazni red kada nema neposlatih bajtova, pre ponovne provere stop.
constexpr DWORD CEKANJE_BEZ_ZAOSTATKA_MS = 50;

/// Početni broj mesta za veze; nizovi se udvostručuju po potrebi.
constexpr uint32_t POCETNO_VEZA = 64;

/// Grupa za select(): FD_SETSIZE je 64 na Windows-u.
constexpr uint32_t GRUPA = FD_SETSIZE;

/// Da li je zastavica postavljena (čitanje uz memorijsku barijeru).
bool Postavljeno(volatile LONG* zastavica)
{
    return InterlockedCompareExchange(zastavica, 0, 0) != 0;
}

/// Čita 64-bitni brojač uz memorijsku barijeru.
uint64_t Procitaj(volatile LONG64* brojac)
{
    return static_cast<uint64_t>(InterlockedCompareExchange64(brojac, 0, 0));
}

/// timeval za select() iz milisekundi.
timeval Timeout(uint64_t ms)
{
    timeval tv;
    tv.tv_sec = static_cast<long>(ms / 1000);
    tv.tv_usec = static_cast<long>((ms % 1000) * 1000);
    return tv;
}

/// Udvostručuje nizove veze i cekaju. Vraća false ako alokacija ne uspe; nizovi ostaju isti.
bool ProsiriNizove(Slanje* s)
{
    const uint32_t novi = s->kapacitet_veza == 0 ? POCETNO_VEZA : s->kapacitet_veza * 2;
    if (novi <= s->kapacitet_veza) {
        return false;
    }
    VezaTx** veze = static_cast<VezaTx**>(malloc(sizeof(VezaTx*) * novi));
    VezaTx** cekaju = static_cast<VezaTx**>(malloc(sizeof(VezaTx*) * novi));
    if (veze == nullptr || cekaju == nullptr) {
        free(veze);
        free(cekaju);
        return false;
    }
    if (s->broj_veza > 0) {
        memcpy(veze, s->veze, sizeof(VezaTx*) * s->broj_veza);
    }
    free(s->veze);
    free(s->cekaju);
    s->veze = veze;
    s->cekaju = cekaju;
    s->kapacitet_veza = novi;
    return true;
}

/// Pravi zapis za novu vezu i dodaje ga u mapu i niz. Vraća nullptr ako nema memorije.
VezaTx* NapraviVezu(Slanje* s, const IdVeze& id)
{
    if (s->broj_veza == s->kapacitet_veza && !ProsiriNizove(s)) {
        return nullptr;
    }
    VezaTx* v = static_cast<VezaTx*>(calloc(1, sizeof(VezaTx)));
    if (v == nullptr) {
        return nullptr;
    }
    v->id = id;
    BajtBafer_Inicijalizuj(&v->tx);
    v->stanje = StanjeTx::AKTIVNA;
    if (!MapaVeza_Dodaj(&s->mapa, id.soket, v)) {
        free(v);
        return nullptr;
    }
    s->veze[s->broj_veza++] = v;
    ++s->otvorenih;
    return v;
}

/// Zapis za vezu `id` po pravilu o identitetu iz slanje.h, ili nullptr ako poruka ne pripada
/// trenutnoj vezi na tom soketu (stariji ili pogrešan broj). Novi zapis nastaje sa prvom
/// porukom, a zapis zatvorene veze se ponovo koristi za noviju vezu na istom handle-u.
/// *nema_memorije je true ako zapis nije mogao da se napravi.
VezaTx* ZapisVeze(Slanje* s, const IdVeze& id, bool* nema_memorije)
{
    *nema_memorije = false;
    VezaTx* v = static_cast<VezaTx*>(MapaVeza_Nadji(&s->mapa, id.soket));
    if (v == nullptr) {
        v = NapraviVezu(s, id);
        *nema_memorije = v == nullptr;
        return v;
    }
    if (v->stanje == StanjeTx::ZATVORENA) {
        if (id.broj <= v->id.broj) {
            return nullptr;  // poruka za vezu koja je već zatvorena
        }
        v->id = id;  // Windows je isti handle dao novoj vezi
        v->stanje = StanjeTx::AKTIVNA;
        v->od_ms = 0;
        ++s->otvorenih;
        return v;
    }
    return v->id.broj == id.broj ? v : nullptr;
}

/// Odbacuje neposlato, zatvara soket i ostavlja zapis kao ZATVORENA, da bi kasnija poruka ili
/// ponovljeni ZATVORI za istu vezu bili prepoznati i kada Windows handle da novoj vezi.
void ZatvoriVezu(Slanje* s, VezaTx* v)
{
    BajtBafer_Oslobodi(&v->tx);
    v->stanje = StanjeTx::ZATVORENA;
    --s->otvorenih;
    SOCKET soket = v->id.soket;
    Soket_Zatvori(&soket);
    InterlockedIncrement64(&s->zatvoreno);
}

/// shutdown(SD_BOTH) i buđenje prijema, da bi T_io prijavila prekid (slanje.h).
void ZatvoriSmerove(Slanje* s, SOCKET soket)
{
    shutdown(soket, SD_BOTH);
    if (s->pod.probudi != nullptr) {
        s->pod.probudi(s->pod.kontekst);
    }
}

/// Prekida vezu: odbacuje neposlato, poziva shutdown() i budi prijem. Brojač može biti nullptr.
void Prekini(Slanje* s, VezaTx* v, volatile LONG64* brojac)
{
    BajtBafer_Isprazni(&v->tx);
    v->stanje = StanjeTx::PREKINUTA;
    if (brojac != nullptr) {
        InterlockedIncrement64(brojac);
    }
    ZatvoriSmerove(s, v->id.soket);
}

/// Šalje iz bafera veze dok send() prima. Posle pražnjenja izvršava odloženi PREKINI.
void PosaljiVezu(Slanje* s, VezaTx* v)
{
    while (BajtBafer_Duzina(&v->tx) > 0) {
        const uint32_t duzina = BajtBafer_Duzina(&v->tx);
        const int deo = duzina > static_cast<uint32_t>(INT_MAX) ? INT_MAX : static_cast<int>(duzina);
        const int poslato = send(v->id.soket, reinterpret_cast<const char*>(BajtBafer_Podaci(&v->tx)),
                                 deo, 0);
        if (poslato > 0) {
            BajtBafer_Ukloni(&v->tx, static_cast<uint32_t>(poslato));
            InterlockedExchangeAdd64(&s->bajtova, poslato);
            continue;
        }
        if (poslato == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK) {
            return;
        }
        Prekini(s, v, &s->gresaka_slanja);  // npr. WSAECONNRESET: T_io će videti isto
        return;
    }
    if (v->stanje == StanjeTx::ZA_PREKID) {
        Prekini(s, v, &s->prekinuto_na_zahtev);
    }
}

/// ZATVORI: odbacuje bafer i zatvara soket (slanje.h). Ponovljen ili zakasneli ZATVORI se
/// odbacuje, da ne bi zatvorio novu vezu koja je dobila isti handle.
void ObradiZatvori(Slanje* s, const Poruka* p)
{
    bool nema_memorije = false;
    VezaTx* v = ZapisVeze(s, p->veza, &nema_memorije);
    if (v != nullptr) {
        ZatvoriVezu(s, v);
        return;
    }
    if (!nema_memorije) {
        InterlockedIncrement64(&s->odbaceno);
        return;
    }
    // Bez zapisa soket se ipak zatvara: ZATVORI je jedini trenutak kada sme.
    InterlockedIncrement64(&s->nema_memorije);
    SOCKET soket = p->veza.soket;
    Soket_Zatvori(&soket);
    InterlockedIncrement64(&s->zatvoreno);
}

/// PREKINI: shutdown() odmah ako je bafer prazan, inače posle pražnjenja.
void ObradiPrekini(Slanje* s, const Poruka* p)
{
    bool nema_memorije = false;
    VezaTx* v = ZapisVeze(s, p->veza, &nema_memorije);
    if (nema_memorije) {
        // Bez zapisa veza ne može da se označi, ali se ipak prekida. Ako kasnija poruka
        // napravi zapis, send() vrati WSAESHUTDOWN i veza se tada označi kao prekinuta.
        InterlockedIncrement64(&s->nema_memorije);
        InterlockedIncrement64(&s->prekinuto_na_zahtev);
        ZatvoriSmerove(s, p->veza.soket);
        return;
    }
    if (v == nullptr || v->stanje != StanjeTx::AKTIVNA) {
        InterlockedIncrement64(&s->odbaceno);
        return;
    }
    v->stanje = StanjeTx::ZA_PREKID;
    if (BajtBafer_Duzina(&v->tx) == 0) {
        Prekini(s, v, &s->prekinuto_na_zahtev);
    }
}

/// Mrežna poruka: serijalizuje je na kraj bafera veze.
void ObradiMreznu(Slanje* s, const Poruka* p, uint64_t sada)
{
    uint8_t bajtovi[MAX_PORUKA_B];
    const int n = Protokol_Serijalizuj(p, bajtovi, static_cast<int>(sizeof(bajtovi)));
    if (n <= 0) {
        InterlockedIncrement64(&s->odbaceno);
        return;
    }
    bool nema_memorije = false;
    VezaTx* v = ZapisVeze(s, p->veza, &nema_memorije);
    if (nema_memorije) {
        // Izgubljena poruka bi pokvarila protokol te veze, pa se veza prekida (isto pravilo
        // za kasniji zapis kao u ObradiPrekini).
        InterlockedIncrement64(&s->nema_memorije);
        InterlockedIncrement64(&s->odbaceno);
        ZatvoriSmerove(s, p->veza.soket);
        return;
    }
    if (v == nullptr || v->stanje != StanjeTx::AKTIVNA) {
        InterlockedIncrement64(&s->odbaceno);
        return;
    }
    const bool bio_prazan = BajtBafer_Duzina(&v->tx) == 0;
    if (!BajtBafer_Dodaj(&v->tx, bajtovi, static_cast<uint32_t>(n))) {
        InterlockedIncrement64(&s->nema_memorije);
        InterlockedIncrement64(&s->odbaceno);
        Prekini(s, v, nullptr);
        return;
    }
    if (bio_prazan) {
        v->od_ms = sada;
    }
    InterlockedIncrement64(&s->poruka);
    if (BajtBafer_Duzina(&v->tx) > s->pod.tx_max_b) {
        Prekini(s, v, &s->prekinuto_sporih);
    }
}

/// Jedna poruka iz izlaznog reda. Posle roka za gašenje obrađuje se samo ZATVORI.
void Obradi(Slanje* s, const Poruka* p, uint64_t sada, bool posle_roka)
{
    if (p->veza.broj == 0 || p->veza.soket == INVALID_SOCKET) {
        InterlockedIncrement64(&s->odbaceno);
        return;
    }
    if (p->tip == TipPoruke::ZATVORI) {
        ObradiZatvori(s, p);
    } else if (posle_roka) {
        InterlockedIncrement64(&s->odbaceno);
    } else if (p->tip == TipPoruke::PREKINI) {
        ObradiPrekini(s, p);
    } else if (Poruka_JeMrezna(p->tip)) {
        ObradiMreznu(s, p, sada);
    } else {
        InterlockedIncrement64(&s->odbaceno);
    }
}

/// Puni s->cekaju vezama koje imaju neposlate bajtove i vraća njihov broj. Usput prekida
/// veze čiji se bafer nije ispraznio za spor_ms.
uint32_t SkupiCekaju(Slanje* s, uint64_t sada, bool proveri_spore)
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < s->broj_veza; ++i) {
        VezaTx* v = s->veze[i];
        if (BajtBafer_Duzina(&v->tx) == 0) {
            continue;
        }
        if (proveri_spore && sada - v->od_ms >= s->pod.spor_ms) {
            Prekini(s, v, &s->prekinuto_sporih);
            continue;
        }
        s->cekaju[n++] = v;
    }
    return n;
}

/// Puni fd_set soketima iz grupe g (najviše GRUPA veza iz s->cekaju).
void NapuniGrupu(const Slanje* s, uint32_t n, uint32_t g, fd_set* skup)
{
    FD_ZERO(skup);
    const uint32_t kraj = (g + 1) * GRUPA < n ? (g + 1) * GRUPA : n;
    for (uint32_t i = g * GRUPA; i < kraj; ++i) {
        FD_SET(s->cekaju[i]->id.soket, skup);
    }
}

/// Obilazi sve grupe bez čekanja, počev od rotirane, i šalje na spremnim soketima.
/// Vraća broj veza kojima je posle toga ostalo neposlatih bajtova.
uint32_t PosaljiGrupe(Slanje* s, uint64_t sada)
{
    const uint32_t n = SkupiCekaju(s, sada, true);
    if (n > 0) {
        const uint32_t grupa = (n + GRUPA - 1) / GRUPA;
        const uint32_t prva = s->rotacija++ % grupa;
        for (uint32_t k = 0; k < grupa; ++k) {
            const uint32_t g = (prva + k) % grupa;
            fd_set pisanje;
            NapuniGrupu(s, n, g, &pisanje);
            timeval nula = Timeout(0);
            const int spremno = select(0, nullptr, &pisanje, nullptr, &nula);
            const uint32_t kraj = (g + 1) * GRUPA < n ? (g + 1) * GRUPA : n;
            for (uint32_t i = g * GRUPA; i < kraj; ++i) {
                VezaTx* v = s->cekaju[i];
                // Pri grešci select() (npr. soket koji je u međuvremenu zatvoren) svaki soket
                // grupe se proba direktno, da greška izađe kroz send() i veza se prekine.
                if (spremno == SOCKET_ERROR || FD_ISSET(v->id.soket, &pisanje)) {
                    PosaljiVezu(s, v);
                }
            }
        }
    }
    return SkupiCekaju(s, sada, false);
}

/// Čeka najviše `ms` da neka od `n` veza iz s->cekaju postane spremna za pisanje. Čeka se na
/// jednoj grupi (rotiranoj), jer select() prima najviše FD_SETSIZE soketa; ostale grupe
/// dolaze na red u sledećim krugovima.
void CekajPisanje(Slanje* s, uint32_t n, uint64_t ms)
{
    const uint32_t grupa = (n + GRUPA - 1) / GRUPA;
    fd_set pisanje;
    NapuniGrupu(s, n, s->rotacija % grupa, &pisanje);
    timeval tv = Timeout(ms);
    if (select(0, nullptr, &pisanje, nullptr, &tv) == SOCKET_ERROR) {
        Sleep(1);  // greška se obrađuje pri sledećem slanju; ne vrteti se u mestu
    }
}

/// Ažurira brojače veza na kraju kruga.
void ObjaviStanje(Slanje* s, uint32_t sa_podacima)
{
    InterlockedExchange(&s->veza_tx, static_cast<LONG>(s->otvorenih));
    InterlockedExchange(&s->sa_podacima, static_cast<LONG>(sa_podacima));
    if (static_cast<LONG>(sa_podacima) > s->najvise_sa_podacima) {
        InterlockedExchange(&s->najvise_sa_podacima, static_cast<LONG>(sa_podacima));
    }
}

/// Posle roka za gašenje: iz reda zatvara još samo predate sokete (ZATVORI), a neposlate
/// bajtove broji. Sokete sa kojih T_io još čita ne zatvara.
void ZavrsiPosleRoka(Slanje* s)
{
    Poruka p;
    while (Red_Uzmi(s->izlaz, &p, 0) == IshodReda::Preuzeto) {
        Obradi(s, &p, GetTickCount64(), true);
    }
    for (uint32_t i = 0; i < s->broj_veza; ++i) {
        InterlockedExchangeAdd64(&s->neposlato_b, BajtBafer_Duzina(&s->veze[i]->tx));
    }
}

/// Petlja niti T_send.
unsigned __stdcall Slanje_Petlja(void* arg)
{
    Slanje* s = static_cast<Slanje*>(arg);
    bool gasenje = false;
    uint64_t rok = 0;
    uint32_t sa_podacima = 0;

    for (;;) {
        uint64_t sada = GetTickCount64();
        if (!gasenje && (Postavljeno(&s->stop) || Red_JeZatvoren(s->izlaz))) {
            gasenje = true;
            rok = sada + s->pod.gasenje_ms;
        }
        if (gasenje && sada >= rok) {
            break;
        }

        // 1. Izlazni red. Sa zaostatkom se ne čeka, jer čekanje ide na writefds.
        DWORD cekaj = sa_podacima > 0 ? 0 : CEKANJE_BEZ_ZAOSTATKA_MS;
        if (gasenje && rok - sada < cekaj) {
            cekaj = static_cast<DWORD>(rok - sada);
        }
        bool red_gotov = false;
        bool rok_istekao = false;
        for (uint32_t i = 0; i < PORUKA_PO_KRUGU && !rok_istekao; ++i) {
            Poruka p;
            const IshodReda ishod = Red_Uzmi(s->izlaz, &p, i == 0 ? cekaj : 0);
            if (ishod != IshodReda::Preuzeto) {
                red_gotov = ishod == IshodReda::Zatvoreno;
                break;
            }
            sada = GetTickCount64();
            rok_istekao = gasenje && sada >= rok;
            Obradi(s, &p, sada, rok_istekao);
        }

        // 2. Slanje po grupama.
        sada = GetTickCount64();
        if (rok_istekao || (gasenje && sada >= rok)) {
            break;
        }
        sa_podacima = PosaljiGrupe(s, sada);
        ObjaviStanje(s, sa_podacima);
        if (red_gotov && sa_podacima == 0) {
            break;  // red je zatvoren i prazan, a sve je poslato
        }

        // 3. Čekanje da neka veza primi još podataka.
        if (sa_podacima > 0) {
            sada = GetTickCount64();
            uint64_t ms = Konst::TX_CEKANJE_MS;
            if (gasenje) {
                const uint64_t ostalo = rok > sada ? rok - sada : 0;
                ms = ostalo < ms ? ostalo : ms;
            }
            CekajPisanje(s, sa_podacima, ms);
        }
    }

    ZavrsiPosleRoka(s);
    ObjaviStanje(s, SkupiCekaju(s, GetTickCount64(), false));
    return 0;
}

}  // namespace

SlanjePodesavanja Slanje_Podrazumevano()
{
    SlanjePodesavanja pod;
    pod.tx_max_b = Konst::TX_MAX_B;
    pod.spor_ms = Konst::TX_SPOR_MS;
    pod.gasenje_ms = Konst::GASENJE_SLANJE_MS;
    pod.probudi = nullptr;
    pod.kontekst = nullptr;
    return pod;
}

bool Slanje_Pokreni(Slanje* s, Red* izlaz, const SlanjePodesavanja* pod)
{
    memset(s, 0, sizeof(Slanje));
    if (izlaz == nullptr) {
        return false;
    }
    s->izlaz = izlaz;
    s->pod = pod != nullptr ? *pod : Slanje_Podrazumevano();
    s->pokrenuto = true;
    if (!MapaVeza_Inicijalizuj(&s->mapa, POCETNO_VEZA) || !ProsiriNizove(s)) {
        Slanje_Oslobodi(s);
        return false;
    }
    const uintptr_t h = _beginthreadex(nullptr, 0, Slanje_Petlja, s, 0, nullptr);
    if (h == 0) {
        Slanje_Oslobodi(s);
        return false;
    }
    s->nit = reinterpret_cast<HANDLE>(h);
    return true;
}

void Slanje_Zaustavi(Slanje* s)
{
    if (!s->pokrenuto || s->nit == nullptr) {
        return;
    }
    // Prvo red, pa zastavica: kada T_send počne gašenje, novi ZATVORI više ne može da uđe u
    // red posle njegovog poslednjeg pražnjenja. Zatvaranje budi T_send ako čeka na prazan red.
    Red_Zatvori(s->izlaz);
    InterlockedExchange(&s->stop, 1);
    WaitForSingleObject(s->nit, INFINITE);
    CloseHandle(s->nit);
    s->nit = nullptr;
}

void Slanje_Oslobodi(Slanje* s)
{
    if (!s->pokrenuto) {
        return;
    }
    Slanje_Zaustavi(s);
    for (uint32_t i = 0; i < s->broj_veza; ++i) {
        BajtBafer_Oslobodi(&s->veze[i]->tx);
        free(s->veze[i]);
    }
    free(s->veze);
    free(s->cekaju);
    s->veze = nullptr;
    s->cekaju = nullptr;
    s->broj_veza = 0;
    s->otvorenih = 0;
    s->kapacitet_veza = 0;
    MapaVeza_Oslobodi(&s->mapa);
    s->pokrenuto = false;
}

void Slanje_Brojaci(Slanje* s, SlanjeBrojaci* b)
{
    memset(b, 0, sizeof(SlanjeBrojaci));
    b->poruka = Procitaj(&s->poruka);
    b->bajtova = Procitaj(&s->bajtova);
    b->zatvoreno = Procitaj(&s->zatvoreno);
    b->prekinuto_sporih = Procitaj(&s->prekinuto_sporih);
    b->prekinuto_na_zahtev = Procitaj(&s->prekinuto_na_zahtev);
    b->gresaka_slanja = Procitaj(&s->gresaka_slanja);
    b->odbaceno = Procitaj(&s->odbaceno);
    b->nema_memorije = Procitaj(&s->nema_memorije);
    b->neposlato_b = Procitaj(&s->neposlato_b);
    b->veza = static_cast<uint32_t>(InterlockedCompareExchange(&s->veza_tx, 0, 0));
    b->sa_podacima = static_cast<uint32_t>(InterlockedCompareExchange(&s->sa_podacima, 0, 0));
    b->najvise_sa_podacima =
        static_cast<uint32_t>(InterlockedCompareExchange(&s->najvise_sa_podacima, 0, 0));
}
