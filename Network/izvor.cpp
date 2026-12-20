/**
 * @file izvor.cpp
 * T_prijem i T_ispis (A6). Opis toka i gašenja je u izvor.h.
 */

#include "izvor.h"

#include "konstante.h"
#include "protokol.h"

#include <process.h>
#include <stdio.h>
#include <stdlib.h>

namespace {

/// Odgovor korenu koji čeka trenutak slanja. Svi kasne isto, pa je lista sortirana po vremenu.
struct OdlozenOdgovor {
    uint64_t salje_ms;
    Poruka   poruka;
};

/// Da li je signalizirano gašenje. Ako nije, čeka najviše `ms`.
bool Stop(const Izvor* iz, DWORD ms)
{
    return WaitForSingleObject(iz->stop, ms) == WAIT_OBJECT_0;
}

// ---------------------------------------------------------------------------------------------
// Slanje i zatvaranje veze
// ---------------------------------------------------------------------------------------------

/// Zatvara vezu i oslobađa njeno mesto. Za koren i prebacuje dodelu u karantin i odbacuje odgovore
/// koji još nisu poslati: njihova snaga je već u dodeli, pa i ona prolazi kroz karantin.
void ZatvoriVezu(Izvor* iz, IzvorVeza* v)
{
    if (v->koren) {
        EnterCriticalSection(&iz->cs);
        IzvorStanje_PrekidKorena(&iz->stanje, GetTickCount64());
        LeaveCriticalSection(&iz->cs);
        Lista_Isprazni(&iz->odlozeni);
    }
    Soket_Zatvori(&v->soket);
    KruzniBafer_Isprazni(&v->rx);
    KruzniBafer_Isprazni(&v->tx);
    v->koren = false;
}

/// Šalje iz izlaznog bafera koliko soket primi. Vraća false ako je veza prekinuta.
bool IsprazniTx(IzvorVeza* v)
{
    uint8_t deo[4096];
    uint32_t n = 0;
    while ((n = KruzniBafer_Zaviri(&v->tx, 0, deo, sizeof(deo))) > 0) {
        const int poslato = send(v->soket, reinterpret_cast<const char*>(deo), static_cast<int>(n), 0);
        if (poslato == SOCKET_ERROR) {
            return WSAGetLastError() == WSAEWOULDBLOCK;
        }
        KruzniBafer_Preskoci(&v->tx, static_cast<uint32_t>(poslato));
    }
    return true;
}

/// Upisuje poruku u izlazni bafer i šalje koliko može. Vraća false ako vezu treba prekinuti, jer je
/// pukla ili je bafer pun (spor koren).
bool Posalji(IzvorVeza* v, const Poruka* p, uint64_t sada_ms)
{
    uint8_t bajtovi[MAX_PORUKA_B];
    const int duzina = Protokol_Serijalizuj(p, bajtovi, MAX_PORUKA_B);
    if (duzina < 0 || KruzniBafer_Slobodno(&v->tx) < static_cast<uint32_t>(duzina)) {
        return false;
    }
    if (KruzniBafer_Popunjeno(&v->tx) == 0) {
        v->tx_od_ms = sada_ms;
    }
    KruzniBafer_Upisi(&v->tx, bajtovi, static_cast<uint32_t>(duzina));
    return IsprazniTx(v);
}

/// Šalje odgovor odmah, a POWER_RESP sa podešenim kašnjenjem. Ako za odlaganje nema memorije,
/// šalje ga odmah, jer koren mora da dobije odgovor.
bool PosaljiOdgovor(Izvor* iz, IzvorVeza* v, const Poruka* odgovor, uint64_t vreme_prijema_ms)
{
    if (odgovor->tip == TipPoruke::POWER_RESP && iz->pod.kasnjenje_ms > 0) {
        const OdlozenOdgovor o = {vreme_prijema_ms + iz->pod.kasnjenje_ms, *odgovor};
        if (Lista_DodajNaKraj(&iz->odlozeni, &o) != nullptr) {
            return true;
        }
    }
    return Posalji(v, odgovor, vreme_prijema_ms);
}

/// Veza korena, ili nullptr ako koren nije povezan.
IzvorVeza* Koren(Izvor* iz)
{
    for (IzvorVeza& v : iz->veze) {
        if (v.koren) {
            return &v;
        }
    }
    return nullptr;
}

/// Šalje odložene odgovore kojima je došlo vreme.
void PosaljiDospele(Izvor* iz, uint64_t sada_ms)
{
    IzvorVeza* koren = Koren(iz);
    for (ListaCvor* prvi = Lista_Prvi(&iz->odlozeni); prvi != nullptr && koren != nullptr;
         prvi = Lista_Prvi(&iz->odlozeni)) {
        if (static_cast<const OdlozenOdgovor*>(Lista_Vrednost(prvi))->salje_ms > sada_ms) {
            return;
        }
        OdlozenOdgovor o;
        Lista_Ukloni(&iz->odlozeni, prvi, &o);
        if (!Posalji(koren, &o.poruka, sada_ms)) {
            ZatvoriVezu(iz, koren);
            return;
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Prijem
// ---------------------------------------------------------------------------------------------

/// Obrađuje jednu poruku sa veze. Vraća false ako vezu treba prekinuti.
bool ObradiPoruku(Izvor* iz, IzvorVeza* v, const Poruka* p)
{
    Poruka odgovor = Poruka_Napravi(TipPoruke::NEPOZNATA);
    EnterCriticalSection(&iz->cs);
    const IzvorIshod ishod = v->koren
                                 ? IzvorStanje_Obradi(&iz->stanje, p, GetTickCount64(), &odgovor)
                                 : IzvorStanje_Registruj(&iz->stanje, p, &odgovor);
    LeaveCriticalSection(&iz->cs);

    switch (ishod) {
    case IzvorIshod::NASTAVI:
        return true;
    case IzvorIshod::ODGOVORI:
        v->koren = true;  // neregistrovana veza ovaj ishod dobija samo kada je prihvaćena
        return PosaljiOdgovor(iz, v, &odgovor, p->vreme_prijema_ms);
    case IzvorIshod::ODGOVORI_PREKINI:
        PosaljiOdgovor(iz, v, &odgovor, p->vreme_prijema_ms);
        return false;
    case IzvorIshod::PREKINI:
        break;
    }
    return false;
}

/// Da li je vezi prošao rok za REGISTER.
bool KasniRegistracija(const IzvorVeza& v, uint64_t sada_ms)
{
    return !v.koren && sada_ms - v.od_ms > IZVOR_REGISTRACIJA_MS;
}

/// Čita sve što je stiglo i obrađuje cele poruke. Vraća false ako vezu treba prekinuti. Poruke
/// primljene pre zatvaranja veze obrađuju se pre prekida.
bool CitajVezu(Izvor* iz, IzvorVeza* v)
{
    bool ziva = true;
    // Do dva recv(): drugi popunjava deo bafera posle prelaska preko kraja niza. Ostatak javlja
    // sledeći select(), pa brz koren ne zadržava ni karantin ni gašenje.
    for (int krug = 0; krug < 2; ++krug) {
        uint32_t slobodno = 0;
        uint8_t* deo = KruzniBafer_SlobodanDeo(&v->rx, &slobodno);
        if (slobodno == 0) {
            break;
        }
        const int primljeno =
            recv(v->soket, reinterpret_cast<char*>(deo), static_cast<int>(slobodno), 0);
        if (primljeno <= 0) {
            // 0 = druga strana je zatvorila vezu
            ziva = primljeno == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK;
            break;
        }
        KruzniBafer_PotvrdiUpis(&v->rx, static_cast<uint32_t>(primljeno));
        if (static_cast<uint32_t>(primljeno) < slobodno) {
            break;
        }
    }

    const uint64_t vreme_prijema = GetTickCount64();
    if (KasniRegistracija(*v, vreme_prijema)) {
        return false;  // rok je prošao posle poslednje redovne provere (ObradiVreme)
    }
    for (;;) {
        Poruka p;
        const int ishod = Protokol_Izvuci(&v->rx, &p);
        if (ishod == 0) {
            return ziva;
        }
        if (ishod < 0) {
            EnterCriticalSection(&iz->cs);
            ++iz->stanje.brojaci.gresaka_protokola;
            LeaveCriticalSection(&iz->cs);
            return false;
        }
        p.vreme_prijema_ms = vreme_prijema;
        if (!ObradiPoruku(iz, v, &p)) {
            return false;
        }
    }
}

/// Prvo slobodno mesto za vezu, ili nullptr.
IzvorVeza* SlobodnoMesto(Izvor* iz)
{
    for (IzvorVeza& v : iz->veze) {
        if (v.soket == INVALID_SOCKET) {
            return &v;
        }
    }
    return nullptr;
}

/// Prihvata jednu vezu na čekanju. Ostale čekaju u redu slušajućeg soketa.
void Prihvati(Izvor* iz)
{
    IzvorVeza* mesto = SlobodnoMesto(iz);
    if (mesto == nullptr) {
        return;
    }
    mesto->soket = Soket_Prihvati(iz->slusa);
    if (mesto->soket == INVALID_SOCKET) {
        if (WSAGetLastError() != WSAEWOULDBLOCK) {
            Stop(iz, 10);  // npr. nema više handle-ova: kratka pauza, da se petlja ne vrti naprazno
        }
        return;
    }
    mesto->od_ms = GetTickCount64();
}

/// Obavlja poslove koji zavise od vremena: karantin, odložene odgovore, vezu koja se nije
/// registrovala i spor koren.
void ObradiVreme(Izvor* iz, uint64_t sada_ms)
{
    EnterCriticalSection(&iz->cs);
    IzvorStanje_Tick(&iz->stanje, sada_ms);
    LeaveCriticalSection(&iz->cs);
    PosaljiDospele(iz, sada_ms);

    for (IzvorVeza& v : iz->veze) {
        if (v.soket == INVALID_SOCKET) {
            continue;
        }
        const bool spora =
            KruzniBafer_Popunjeno(&v.tx) > 0 && sada_ms - v.tx_od_ms > Konst::TX_SPOR_MS;
        if (KasniRegistracija(v, sada_ms) || spora) {
            ZatvoriVezu(iz, &v);
        }
    }
}

/// Najduže čekanje u select(): kraće ako pre toga treba poslati odložen odgovor.
timeval Cekanje(const Izvor* iz, uint64_t sada_ms)
{
    uint64_t ms = Konst::SELECT_TIMEOUT_MS;
    ListaCvor* prvi = Lista_Prvi(&iz->odlozeni);
    if (prvi != nullptr) {
        const uint64_t salje = static_cast<const OdlozenOdgovor*>(Lista_Vrednost(prvi))->salje_ms;
        const uint64_t preostalo = salje > sada_ms ? salje - sada_ms : 0;
        ms = preostalo < ms ? preostalo : ms;
    }
    timeval tv;
    tv.tv_sec = 0;
    tv.tv_usec = static_cast<long>(ms * 1000);
    return tv;
}

/// Petlja T_prijem niti.
unsigned __stdcall Prijem_Petlja(void* arg)
{
    Izvor* iz = static_cast<Izvor*>(arg);
    for (;;) {
        const uint64_t sada = GetTickCount64();
        ObradiVreme(iz, sada);

        fd_set citanje, pisanje;
        FD_ZERO(&citanje);
        FD_ZERO(&pisanje);
        if (SlobodnoMesto(iz) != nullptr) {
            FD_SET(iz->slusa, &citanje);
        }
        for (const IzvorVeza& v : iz->veze) {
            if (v.soket != INVALID_SOCKET) {
                FD_SET(v.soket, &citanje);
                if (KruzniBafer_Popunjeno(&v.tx) > 0) {
                    FD_SET(v.soket, &pisanje);
                }
            }
        }
        const timeval tv = Cekanje(iz, sada);
        const int spremno = select(0, &citanje, &pisanje, nullptr, &tv);
        if (Stop(iz, 0)) {
            break;
        }
        if (spremno == SOCKET_ERROR) {
            // Neki soket više nije ispravan. Prekid svih veza vraća poznato stanje.
            for (IzvorVeza& v : iz->veze) {
                ZatvoriVezu(iz, &v);
            }
            Stop(iz, 10);
            continue;
        }
        if (spremno == 0) {
            continue;
        }

        // Koren ide prvi: ako je njegova veza pukla, agregator koji se baš registruje dobija mesto.
        IzvorVeza* koren = Koren(iz);
        const uint32_t prvi = koren != nullptr ? static_cast<uint32_t>(koren - iz->veze) : 0;
        for (uint32_t i = 0; i < IZVOR_VEZA; ++i) {
            IzvorVeza* v = &iz->veze[(prvi + i) % IZVOR_VEZA];
            if (v->soket == INVALID_SOCKET) {
                continue;
            }
            const bool ziva = (!FD_ISSET(v->soket, &pisanje) || IsprazniTx(v)) &&
                              (!FD_ISSET(v->soket, &citanje) || CitajVezu(iz, v));
            if (!ziva) {
                ZatvoriVezu(iz, v);
            }
        }
        if (FD_ISSET(iz->slusa, &citanje)) {
            Prihvati(iz);
        }
    }

    Soket_Zatvori(&iz->slusa);
    for (IzvorVeza& v : iz->veze) {
        ZatvoriVezu(iz, &v);
    }
    return 0;
}

// ---------------------------------------------------------------------------------------------
// Ispis
// ---------------------------------------------------------------------------------------------

/// Pravi tekst prikaza u baferu koji po potrebi proširuje. Vraća false ako nema šta da se ispiše.
/// Ako nema memorije za veći bafer, prikaz je skraćen.
bool NapraviPrikaz(Izvor* iz, char** tekst, size_t* kapacitet)
{
    for (;;) {
        EnterCriticalSection(&iz->cs);
        const size_t duzina =
            IzvorStanje_Prikaz(&iz->stanje, GetTickCount64(), *tekst, *kapacitet);
        LeaveCriticalSection(&iz->cs);
        if (duzina < *kapacitet) {
            return true;
        }
        const size_t novi = duzina + 256;  // rezerva, da novi red ne traži odmah proširenje
        char* veci = static_cast<char*>(realloc(*tekst, novi));
        if (veci == nullptr) {
            return *kapacitet > 0;
        }
        *tekst = veci;
        *kapacitet = novi;
    }
}

/// Petlja T_ispis niti.
unsigned __stdcall Ispis_Petlja(void* arg)
{
    Izvor* iz = static_cast<Izvor*>(arg);
    char* tekst = nullptr;
    size_t kapacitet = 0;
    while (!Stop(iz, iz->pod.ispis_ms)) {
        if (NapraviPrikaz(iz, &tekst, &kapacitet)) {
            iz->pod.ispisi(tekst, iz->pod.kontekst);
        }
    }
    free(tekst);
    return 0;
}

// ---------------------------------------------------------------------------------------------
// Pokretanje
// ---------------------------------------------------------------------------------------------

/// Pokreće nit, ili vraća nullptr.
HANDLE PokreniNit(unsigned(__stdcall* petlja)(void*), Izvor* iz)
{
    return reinterpret_cast<HANDLE>(_beginthreadex(nullptr, 0, petlja, iz, 0, nullptr));
}

/// Alocira bafere i stanje. Vraća false ako nema memorije ili handle-ova.
bool PripremiStanje(Izvor* iz)
{
    InitializeCriticalSection(&iz->cs);
    iz->cs_ok = true;
    for (IzvorVeza& v : iz->veze) {
        if (!KruzniBafer_Inicijalizuj(&v.rx, Konst::RX_BAFER_B) ||
            !KruzniBafer_Inicijalizuj(&v.tx, Konst::TX_MAX_B)) {
            return false;
        }
    }
    iz->stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    return iz->stop != nullptr && Lista_Inicijalizuj(&iz->odlozeni, sizeof(OdlozenOdgovor)) &&
           IzvorStanje_Inicijalizuj(&iz->stanje, iz->pod.ukupno);
}

}  // namespace

bool Izvor_Pokreni(Izvor* iz, const IzvorPodesavanja* pod, char* greska, size_t kap_greske)
{
    *iz = {};
    iz->pod = *pod;
    iz->slusa = INVALID_SOCKET;
    for (IzvorVeza& v : iz->veze) {
        v.soket = INVALID_SOCKET;
    }

    if (!PripremiStanje(iz)) {
        snprintf(greska, kap_greske, "nema memorije za stanje Izvora");
        Izvor_Zaustavi(iz);
        return false;
    }
    iz->slusa = Soket_Slusaj(pod->port, Konst::LISTEN_RED);
    if (iz->slusa == INVALID_SOCKET) {
        snprintf(greska, kap_greske, "slusanje na portu %u nije uspelo (%d)",
                 static_cast<unsigned>(pod->port), WSAGetLastError());
        Izvor_Zaustavi(iz);
        return false;
    }
    iz->port = Soket_LokalniPort(iz->slusa);

    iz->nit_prijem = PokreniNit(Prijem_Petlja, iz);
    iz->nit_ispis = iz->nit_prijem != nullptr ? PokreniNit(Ispis_Petlja, iz) : nullptr;
    if (iz->nit_ispis == nullptr) {
        snprintf(greska, kap_greske, "niti Izvora nisu pokrenute");
        Izvor_Zaustavi(iz);
        return false;
    }
    return true;
}

void Izvor_Zaustavi(Izvor* iz)
{
    if (!iz->cs_ok) {
        return;
    }
    if (iz->stop != nullptr) {
        SetEvent(iz->stop);
    }
    HANDLE* niti[] = {&iz->nit_prijem, &iz->nit_ispis};
    for (HANDLE* nit : niti) {
        if (*nit != nullptr) {
            WaitForSingleObject(*nit, INFINITE);
            CloseHandle(*nit);
            *nit = nullptr;
        }
    }

    // Niti više ne rade, pa zaključavanje nije potrebno. Veze je zatvorila T_prijem.
    Soket_Zatvori(&iz->slusa);
    for (IzvorVeza& v : iz->veze) {
        KruzniBafer_Oslobodi(&v.rx);
        KruzniBafer_Oslobodi(&v.tx);
    }
    Lista_Oslobodi(&iz->odlozeni);
    iz->brojaci = iz->stanje.brojaci;
    IzvorStanje_Oslobodi(&iz->stanje);
    if (iz->stop != nullptr) {
        CloseHandle(iz->stop);
        iz->stop = nullptr;
    }
    DeleteCriticalSection(&iz->cs);
    iz->cs_ok = false;
}
