/**
 * @file mreza.cpp
 * T_accept i T_io × k (K7). Opis toka i gašenja je u mreza.h.
 */

#include "mreza.h"

#include "protokol.h"

#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {

/// Da li je zastavica postavljena (čitanje uz memorijsku barijeru).
bool Postavljeno(volatile LONG* zastavica)
{
    return InterlockedCompareExchange(zastavica, 0, 0) != 0;
}

/// timeval za select() iz milisekundi.
timeval Timeout(uint32_t ms)
{
    timeval tv;
    tv.tv_sec = static_cast<long>(ms / 1000);
    tv.tv_usec = static_cast<long>((ms % 1000) * 1000);
    return tv;
}

/// Pravi internu poruku vezanu za vezu.
Poruka Dogadjaj(TipPoruke tip, const IdVeze& id)
{
    Poruka p = Poruka_Napravi(tip);
    p.veza = id;
    p.vreme_prijema_ms = GetTickCount64();
    return p;
}

/// Označava da nit više ne čita: ulazni red je zatvoren ili je počelo zaustavljanje.
/// Nit zadržava sve svoje sokete do Mreza_ZaustaviIo (PODELA 5.5, korak 2).
void PrestaniCitanje(NitIo* n)
{
    InterlockedExchange(&n->ulaz_zatvoren, 1);
}

/// Stavlja događaj u ulazni red. Red_Stavi vraća false i kada je red zatvoren i kada nema
/// memorije za proširenje. Pri nedostatku memorije događaj se ne gubi, nego se upis ponavlja
/// dok ne uspe ili dok se red ne zatvori. Vraća false samo kada je nit prestala da čita.
bool Prijavi(NitIo* n, const Poruka* p)
{
    Mreza* m = n->mreza;
    for (;;) {
        if (Red_Stavi(m->ulaz, p)) {
            return true;
        }
        if (Red_JeZatvoren(m->ulaz) || Postavljeno(&m->stop_io)) {
            PrestaniCitanje(n);
            return false;
        }
        InterlockedIncrement64(&m->nema_memorije);
        Sleep(10);
    }
}

/// Uklanja vezu sa indeksom `i` iz skupa niti. Soket ostaje otvoren; vlasnik je sada T_obrada,
/// pa preko ZATVORI T_send.
void UkloniVezu(NitIo* n, uint32_t i)
{
    KruzniBafer_Oslobodi(&n->veze[i].rx);
    --n->broj_veza;
    if (i != n->broj_veza) {
        n->veze[i] = n->veze[n->broj_veza];
    }
    memset(&n->veze[n->broj_veza], 0, sizeof(VezaIo));
    InterlockedDecrement(&n->zauzeto);
}

/// Prijavljuje prekid veze `i` (DISCONNECT ili PARENT_DOWN) i, ako ga red primi, uklanja vezu.
/// Vraća true ako je veza uklonjena.
bool PrijaviPrekid(NitIo* n, uint32_t i)
{
    const VezaIo& v = n->veze[i];
    const Poruka p = Dogadjaj(v.roditelj ? TipPoruke::PARENT_DOWN : TipPoruke::DISCONNECT, v.id);
    if (!Prijavi(n, &p)) {
        return false;
    }
    InterlockedIncrement64(&n->mreza->prekida);
    UkloniVezu(n, i);
    return true;
}

/// Preuzima nove veze iz reda niti. Za vezu ka roditelju prvo prijavljuje PARENT_UP, pa je
/// tek onda dodaje u skup, tako da čitanje počinje posle upisa PARENT_UP (PODELA 5.1).
void PreuzmiNoveVeze(NitIo* n)
{
    NovaVeza nv;
    while (!n->ulaz_zatvoren && n->broj_veza < Konst::MAX_VEZA_PO_TIO &&
           RedSoketa_Uzmi(&n->nove, &nv)) {
        VezaIo* v = &n->veze[n->broj_veza];
        memset(v, 0, sizeof(VezaIo));
        v->id = nv.id;
        v->roditelj = nv.roditelj;
        v->proveri = true;
        const bool ima_bafer = KruzniBafer_Inicijalizuj(&v->rx, Konst::RX_BAFER_B);
        // Veza se dodaje i kada nema memorije za bafer: tada se odmah prijavljuje prekid, a
        // soket i dalje zatvara T_send, kao za svaki drugi prekid.
        ++n->broj_veza;

        if (nv.roditelj) {
            const Poruka gore = Dogadjaj(TipPoruke::PARENT_UP, nv.id);
            if (!Prijavi(n, &gore)) {
                return;
            }
        }
        if (!ima_bafer) {
            fprintf(stderr, "[mreza] nema memorije za RX bafer veze %u\n",
                    static_cast<unsigned>(nv.id.broj));
            PrijaviPrekid(n, n->broj_veza - 1);
        }
    }
}

/// Čita sve što je stiglo na vezu i cele poruke stavlja u ulazni red.
/// Vraća true ako vezu treba prekinuti (uredno zatvaranje, greška soketa ili neispravan format).
/// Poruke primljene pre zatvaranja uvek idu u red pre prekida.
bool CitajVezu(NitIo* n, VezaIo* v)
{
    bool kraj = false;
    // Do dva recv(): drugi popunjava deo bafera posle prelaska preko kraja niza. Ostatak, ako
    // ga ima, javiće sledeći select(), pa jedna brza veza ne zadržava ostale.
    for (int krug = 0; krug < 2; ++krug) {
        uint32_t slobodno = 0;
        uint8_t* deo = KruzniBafer_SlobodanDeo(&v->rx, &slobodno);
        if (slobodno == 0) {
            break;
        }
        const int primljeno = recv(v->id.soket, reinterpret_cast<char*>(deo),
                                   static_cast<int>(slobodno), 0);
        if (primljeno > 0) {
            KruzniBafer_PotvrdiUpis(&v->rx, static_cast<uint32_t>(primljeno));
            if (static_cast<uint32_t>(primljeno) < slobodno) {
                break;
            }
            continue;
        }
        if (primljeno == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK) {
            break;
        }
        kraj = true;  // 0 = druga strana je zatvorila vezu; ostalo je greška soketa
        break;
    }

    // Sve poruke koje su ovim čitanjem postale cele dobijaju isto vreme prijema, uzeto pre
    // mogućeg čekanja na pun ulazni red, da im se rok ne bi produžio (PODELA 5.3).
    const uint64_t vreme_prijema = GetTickCount64();
    for (;;) {
        Poruka p;
        const int r = Protokol_Izvuci(&v->rx, &p);
        if (r == 0) {
            break;
        }
        if (r < 0) {
            InterlockedIncrement64(&n->mreza->gresaka_formata);
            return true;
        }
        p.veza = v->id;
        p.vreme_prijema_ms = vreme_prijema;
        if (!Prijavi(n, &p)) {
            return false;  // red je zatvoren; veza ostaje niti do zaustavljanja
        }
        InterlockedIncrement64(&n->mreza->primljeno);
    }
    return kraj;
}

/// Posle greške select() traži sokete koji više nisu važeći (npr. WSAENOTSOCK) i prijavljuje ih
/// kao prekinute, da nit ne bi stalno ponavljala istu grešku.
void ProveriSokete(NitIo* n)
{
    for (uint32_t i = 0; i < n->broj_veza && !n->ulaz_zatvoren;) {
        int tip = 0;
        int duzina = static_cast<int>(sizeof(tip));
        if (getsockopt(n->veze[i].id.soket, SOL_SOCKET, SO_TYPE, reinterpret_cast<char*>(&tip),
                       &duzina) == SOCKET_ERROR &&
            PrijaviPrekid(n, i)) {
            continue;
        }
        ++i;
    }
    Sleep(1);
}

/// Petlja T_io niti.
unsigned __stdcall NitIo_Petlja(void* arg)
{
    NitIo* n = static_cast<NitIo*>(arg);
    Mreza* m = n->mreza;

    for (;;) {
        // Zaustavljanje se proverava i pre select(), jer je signal možda potrošen u
        // Budjenje_Isprazni zajedno sa buđenjem za novu vezu.
        if (Postavljeno(&m->stop_io)) {
            break;
        }
        // Korak 2 gašenja: zatvoren ulazni red se primećuje i kada nijedan događaj nije odbijen.
        if (!n->ulaz_zatvoren && Red_JeZatvoren(m->ulaz)) {
            PrestaniCitanje(n);
        }

        fd_set citanje;
        FD_ZERO(&citanje);
        FD_SET(n->budjenje.soket, &citanje);
        if (!n->ulaz_zatvoren) {
            for (uint32_t i = 0; i < n->broj_veza; ++i) {
                FD_SET(n->veze[i].id.soket, &citanje);
            }
        }
        timeval tv = Timeout(Konst::SELECT_TIMEOUT_MS);
        const int spremno = select(0, &citanje, nullptr, nullptr, &tv);

        if (Postavljeno(&m->stop_io)) {
            break;
        }
        if (spremno == SOCKET_ERROR) {
            if (n->ulaz_zatvoren) {
                Sleep(1);
            } else {
                ProveriSokete(n);
            }
            continue;
        }
        if (spremno > 0 && FD_ISSET(n->budjenje.soket, &citanje)) {
            Budjenje_Isprazni(&n->budjenje);
        }
        if (n->ulaz_zatvoren) {
            continue;
        }
        PreuzmiNoveVeze(n);

        // Lokalni shutdown() koji T_send pozove za sporu ili prekinutu vezu ne budi select().
        // Zato T_send posle njega pozove Mreza_ProbudiIo, koja postavi citaj_sve, a nit tada
        // proba recv() na svim vezama (prekinuta odmah vraća WSAESHUTDOWN, ostale
        // WSAEWOULDBLOCK). Zastavica se gleda posle svakog select()-a, i posle isteka, pa
        // prekid ne zavisi od toga da li je UDP buđenje stiglo. Tek preuzete veze (proveri) se
        // čitaju odmah, jer je T_send mogao da ih prekine dok su čekale u redu novih veza.
        const bool citaj_sve = InterlockedExchange(&n->citaj_sve, 0) != 0;
        for (uint32_t i = 0; i < n->broj_veza && !n->ulaz_zatvoren;) {
            VezaIo* v = &n->veze[i];
            const bool citaj = citaj_sve || v->proveri ||
                               (spremno > 0 && FD_ISSET(v->id.soket, &citanje));
            v->proveri = false;
            if (citaj && CitajVezu(n, v) && !n->ulaz_zatvoren && PrijaviPrekid(n, i)) {
                continue;  // na mesto i je došla poslednja veza; proverava se u istom prolazu
            }
            ++i;
        }
    }

    // Korak 4 gašenja: zatvoriti sokete koji su još u skupu ove niti.
    while (n->broj_veza > 0) {
        VezaIo* v = &n->veze[n->broj_veza - 1];
        Soket_Zatvori(&v->id.soket);
        UkloniVezu(n, n->broj_veza - 1);
    }
    return 0;
}

/// Pravi i pokreće novu T_io nit. Poziva se pod m->cs. Vraća nullptr pri grešci.
NitIo* NapraviNitIo(Mreza* m)
{
    NitIo* n = static_cast<NitIo*>(calloc(1, sizeof(NitIo)));
    if (n == nullptr) {
        return nullptr;
    }
    n->mreza = m;
    n->budjenje.soket = INVALID_SOCKET;
    if (!Budjenje_Napravi(&n->budjenje)) {
        free(n);
        return nullptr;
    }
    if (!RedSoketa_Inicijalizuj(&n->nove, Konst::MAX_VEZA_PO_TIO)) {
        Budjenje_Zatvori(&n->budjenje);
        free(n);
        return nullptr;
    }
    const uintptr_t h = _beginthreadex(nullptr, 0, NitIo_Petlja, n, 0, nullptr);
    if (h == 0) {
        RedSoketa_Oslobodi(&n->nove);
        Budjenje_Zatvori(&n->budjenje);
        free(n);
        return nullptr;
    }
    n->nit = reinterpret_cast<HANDLE>(h);
    return n;
}

/// Petlja T_accept niti: čeka vezu ili buđenje, prihvata sve veze na čekanju i predaje ih T_io.
unsigned __stdcall Accept_Petlja(void* arg)
{
    Mreza* m = static_cast<Mreza*>(arg);
    while (!Postavljeno(&m->stop_prijem)) {
        fd_set citanje;
        FD_ZERO(&citanje);
        FD_SET(m->slusa, &citanje);
        FD_SET(m->budjenje_accept.soket, &citanje);
        timeval tv = Timeout(Konst::SELECT_TIMEOUT_MS);
        const int spremno = select(0, &citanje, nullptr, nullptr, &tv);
        if (Postavljeno(&m->stop_prijem)) {
            break;
        }
        if (spremno == SOCKET_ERROR) {
            Sleep(10);
            continue;
        }
        if (spremno == 0) {
            continue;
        }
        if (FD_ISSET(m->budjenje_accept.soket, &citanje)) {
            Budjenje_Isprazni(&m->budjenje_accept);
        }
        if (!FD_ISSET(m->slusa, &citanje)) {
            continue;
        }
        // Zastavica se proverava pre svakog accept(), da neprekidan dolazak veza ne zadrži
        // Mreza_ZaustaviPrijem.
        while (!Postavljeno(&m->stop_prijem)) {
            SOCKET s = Soket_Prihvati(m->slusa);
            if (s == INVALID_SOCKET) {
                if (WSAGetLastError() != WSAEWOULDBLOCK) {
                    Sleep(10);  // npr. nema više handle-ova; ne vrteti petlju naprazno
                }
                break;
            }
            InterlockedIncrement64(&m->prihvaceno);
            const IdVeze id = Mreza_NoviId(m, s);
            if (!Mreza_PredajVezu(m, &id, false)) {
                fprintf(stderr, "[mreza] veza odbijena: sve T_io niti su pune ili je gašenje\n");
                Soket_Zatvori(&s);
            }
        }
    }
    return 0;
}

}  // namespace

bool Mreza_Pokreni(Mreza* m, Red* ulaz, SOCKET slusa)
{
    memset(m, 0, sizeof(Mreza));
    m->slusa = INVALID_SOCKET;
    m->budjenje_accept.soket = INVALID_SOCKET;
    if (ulaz == nullptr) {
        return false;
    }
    m->ulaz = ulaz;
    InitializeCriticalSection(&m->cs);
    m->pokrenuta = true;

    if (slusa != INVALID_SOCKET) {
        if (!Budjenje_Napravi(&m->budjenje_accept)) {
            Mreza_Oslobodi(m);
            return false;
        }
        m->slusa = slusa;
        const uintptr_t h = _beginthreadex(nullptr, 0, Accept_Petlja, m, 0, nullptr);
        if (h == 0) {
            m->slusa = INVALID_SOCKET;  // soket ostaje pozivaocu
            Mreza_Oslobodi(m);
            return false;
        }
        m->nit_accept = reinterpret_cast<HANDLE>(h);
    }
    return true;
}

IdVeze Mreza_NoviId(Mreza* m, SOCKET s)
{
    IdVeze id;
    id.soket = s;
    // 0 znači „nema veze“ (tipovi.h), pa se preskače i posle prelivanja brojača.
    do {
        id.broj = static_cast<uint32_t>(InterlockedIncrement(&m->sledeci_broj));
    } while (id.broj == 0);
    return id;
}

bool Mreza_PredajVezu(Mreza* m, const IdVeze* id, bool roditelj)
{
    bool predato = false;
    EnterCriticalSection(&m->cs);
    if (!m->zaustavljeno) {
        NitIo* izabrana = nullptr;
        for (uint32_t i = 0; i < m->broj_niti; ++i) {
            if (InterlockedCompareExchange(&m->niti[i]->zauzeto, 0, 0) <
                static_cast<LONG>(Konst::MAX_VEZA_PO_TIO)) {
                izabrana = m->niti[i];
                break;
            }
        }
        if (izabrana == nullptr && m->broj_niti < Konst::MAX_TIO_NITI) {
            izabrana = NapraviNitIo(m);
            if (izabrana != nullptr) {
                m->niti[m->broj_niti++] = izabrana;
            }
        }
        if (izabrana != nullptr) {
            // zauzeto se povećava pre upisa, pa nit ne može da primi više od 63 veze; samo
            // ova funkcija ga povećava, i to pod m->cs.
            InterlockedIncrement(&izabrana->zauzeto);
            NovaVeza nv;
            nv.id = *id;
            nv.roditelj = roditelj;
            predato = RedSoketa_Stavi(&izabrana->nove, &nv);
            if (predato) {
                Budjenje_Posalji(&izabrana->budjenje);
            } else {
                InterlockedDecrement(&izabrana->zauzeto);
            }
        }
    }
    LeaveCriticalSection(&m->cs);
    if (!predato) {
        InterlockedIncrement64(&m->odbijeno);
    }
    return predato;
}

void Mreza_ProbudiIo(Mreza* m)
{
    if (m == nullptr || !m->pokrenuta) {
        return;
    }
    EnterCriticalSection(&m->cs);
    for (uint32_t i = 0; i < m->broj_niti; ++i) {
        // Zastavica pre buđenja: i ako UDP datagram ne stigne, nit je vidi posle isteka select().
        InterlockedExchange(&m->niti[i]->citaj_sve, 1);
        Budjenje_Posalji(&m->niti[i]->budjenje);
    }
    LeaveCriticalSection(&m->cs);
}

void Mreza_ProbudiIoPovratno(void* mreza)
{
    Mreza_ProbudiIo(static_cast<Mreza*>(mreza));
}

void Mreza_ZaustaviPrijem(Mreza* m)
{
    if (!m->pokrenuta) {
        return;
    }
    InterlockedExchange(&m->stop_prijem, 1);
    if (m->nit_accept != nullptr) {
        Budjenje_Posalji(&m->budjenje_accept);
        WaitForSingleObject(m->nit_accept, INFINITE);
        CloseHandle(m->nit_accept);
        m->nit_accept = nullptr;
    }
    Soket_Zatvori(&m->slusa);
    Budjenje_Zatvori(&m->budjenje_accept);
}

void Mreza_ZaustaviIo(Mreza* m)
{
    if (!m->pokrenuta) {
        return;
    }
    EnterCriticalSection(&m->cs);
    m->zaustavljeno = true;
    InterlockedExchange(&m->stop_io, 1);
    for (uint32_t i = 0; i < m->broj_niti; ++i) {
        Budjenje_Posalji(&m->niti[i]->budjenje);
    }
    LeaveCriticalSection(&m->cs);

    // Ulazni red je po koraku 2 već zatvoren. Ako nije, a postoji T_io, zatvara se ovde: UDP
    // buđenje prekida select(), ali ne i čekanje u Red_Stavi na punom redu. Bez T_io niti
    // (npr. posle neuspelog Mreza_Pokreni) red pozivaoca ostaje netaknut.
    if (m->broj_niti > 0) {
        Red_Zatvori(m->ulaz);
    }

    // Posle zaustavljeno = true niko ne menja niti[], pa se čeka bez zaključavanja.
    for (uint32_t i = 0; i < m->broj_niti; ++i) {
        NitIo* n = m->niti[i];
        if (n->nit != nullptr) {
            WaitForSingleObject(n->nit, INFINITE);
            CloseHandle(n->nit);
            n->nit = nullptr;
        }
    }
}

void Mreza_Oslobodi(Mreza* m)
{
    if (!m->pokrenuta) {
        return;
    }
    Mreza_ZaustaviPrijem(m);
    Mreza_ZaustaviIo(m);
    for (uint32_t i = 0; i < m->broj_niti; ++i) {
        NitIo* n = m->niti[i];
        // Korak 4 i 5: za sokete koji su ostali u redu novih veza odgovara glavna nit.
        RedSoketa_Zatvori(&n->nove);
        NovaVeza nv;
        while (RedSoketa_Uzmi(&n->nove, &nv)) {
            Soket_Zatvori(&nv.id.soket);
        }
        RedSoketa_Oslobodi(&n->nove);
        Budjenje_Zatvori(&n->budjenje);
        free(n);
        m->niti[i] = nullptr;
    }
    m->broj_niti = 0;
    DeleteCriticalSection(&m->cs);
    m->pokrenuta = false;
}

void Mreza_Brojaci(Mreza* m, MrezaBrojaci* b)
{
    memset(b, 0, sizeof(MrezaBrojaci));
    if (!m->pokrenuta) {
        return;
    }
    EnterCriticalSection(&m->cs);
    b->niti_io = m->broj_niti;
    for (uint32_t i = 0; i < m->broj_niti; ++i) {
        NitIo* n = m->niti[i];
        b->aktivnih_veza += static_cast<uint32_t>(InterlockedCompareExchange(&n->zauzeto, 0, 0));
        if (Postavljeno(&n->ulaz_zatvoren)) {
            ++b->niti_bez_ulaza;
        }
    }
    LeaveCriticalSection(&m->cs);
    b->prihvaceno = static_cast<uint64_t>(InterlockedCompareExchange64(&m->prihvaceno, 0, 0));
    b->odbijeno = static_cast<uint64_t>(InterlockedCompareExchange64(&m->odbijeno, 0, 0));
    b->primljeno = static_cast<uint64_t>(InterlockedCompareExchange64(&m->primljeno, 0, 0));
    b->prekida = static_cast<uint64_t>(InterlockedCompareExchange64(&m->prekida, 0, 0));
    b->gresaka_formata =
        static_cast<uint64_t>(InterlockedCompareExchange64(&m->gresaka_formata, 0, 0));
    b->nema_memorije = static_cast<uint64_t>(InterlockedCompareExchange64(&m->nema_memorije, 0, 0));
}
