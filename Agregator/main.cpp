/**
 * @file main.cpp
 * Agregator: glavna nit (K9, K11). Učitava konfiguraciju, pokreće sve niti čvora
 * (Cvor_Pokreni), čeka q ili Ctrl+C i uredno gasi čvor po PODELA_RADA 5.5 (Cvor_Zaustavi), pa
 * WSACleanup.
 *
 * T_obrada je prava obrada iz A4 i A5 (obrada.h): pravila budžeta, rokovi i prekidi. Posle
 * PARENT_DOWN ona traži novu vezu ka roditelju preko Roditelj_PonovoPovezi (PODELA 5.4). Kada
 * se čvor ugasi, T_obrada više ne radi, pa glavna nit bez zaključavanja čita završno stanje,
 * proverava invarijante i upisuje trag za T2 (Trag_Sacuvaj).
 */

#include "cvor.h"
#include "obrada.h"
#include "roditelj.h"
#include "soketi.h"

#include <conio.h>
#include <stdio.h>

namespace {

/// Postavlja ga Ctrl+C (ili zatvaranje konzole); glavna nit tada počinje gašenje.
HANDLE g_stop = nullptr;

/// Štiti g_stop: rukovalac koji je već pokrenut radi i posle svog uklanjanja, pa ne sme da
/// koristi zatvoren handle (isto kao u Izvoru).
SRWLOCK g_brava = SRWLOCK_INIT;

/// Traži zaustavljanje, ako glavna nit već nije zatvorila g_stop. Sme iz bilo koje niti.
void ZatraziStop()
{
    AcquireSRWLockExclusive(&g_brava);
    if (g_stop != nullptr) {
        SetEvent(g_stop);
    }
    ReleaseSRWLockExclusive(&g_brava);
}

/// Zatvara g_stop pri izlasku. Posle toga ZatraziStop nema dejstvo.
void ZatvoriStop()
{
    AcquireSRWLockExclusive(&g_brava);
    if (g_stop != nullptr) {
        CloseHandle(g_stop);
        g_stop = nullptr;
    }
    ReleaseSRWLockExclusive(&g_brava);
}

/// 1 kada glavna nit završi Cvor_Zaustavi (za CTRL_CLOSE_EVENT).
volatile LONG g_ugaseno = 0;

/// Rukovalac konzolnih signala. Radi u posebnoj niti koju pravi Windows, pa samo postavlja event.
/// Pri zatvaranju prozora Windows prekida proces čim se rukovalac vrati, pa on tada čeka da
/// glavna nit završi uredno gašenje (Windows daje oko 5 s).
BOOL WINAPI KonzolniSignal(DWORD signal)
{
    switch (signal) {
    case CTRL_C_EVENT:
    case CTRL_BREAK_EVENT:
        ZatraziStop();
        return TRUE;
    case CTRL_CLOSE_EVENT: {
        ZatraziStop();
        const ULONGLONG rok = GetTickCount64() + 4500;
        while (InterlockedCompareExchange(&g_ugaseno, 0, 0) == 0 && GetTickCount64() < rok) {
            Sleep(20);
        }
        return TRUE;
    }
    default:
        return FALSE;
    }
}

/// Čeka q (ili Q) sa tastature ili Ctrl+C.
void CekajKraj()
{
    for (;;) {
        if (WaitForSingleObject(g_stop, 100) == WAIT_OBJECT_0) {
            return;
        }
        while (_kbhit()) {
            const int znak = _getch();
            if (znak == 0 || znak == 0xE0) {
                _getch();  // prošireni taster (strelice, Page Down = 0xE0 'Q'): drugi bajt nije znak
                continue;
            }
            if (znak == 'q' || znak == 'Q') {
                return;
            }
        }
    }
}

/// Poziva ga T_obrada 2 s posle PARENT_DOWN: T_roditelj tada otvara novu vezu.
void PonovoPovezi(void* kontekst, const IdVeze* stara)
{
    Roditelj_PonovoPovezi(static_cast<Roditelj*>(kontekst), stara);
}

/// Telo niti T_obrada (CvorPodesavanja::obrada): Obrada_Petlja nad stanjem iz main-a.
unsigned __stdcall NitPraveObrade(void* arg)
{
    ObradaOkruzenje* ok = static_cast<ObradaOkruzenje*>(arg);
    Obrada_Petlja(static_cast<Obrada*>(ok->stanje), ok->ulaz, ok->izlaz, PonovoPovezi,
                  ok->roditelj);
    return 0;
}

/// Snaga u W kao "kW.mmm".
void IspisiKw(const char* ime, uint64_t vati)
{
    printf(" %s=%llu.%03llu", ime, static_cast<unsigned long long>(vati / 1000),
           static_cast<unsigned long long>(vati % 1000));
}

/// Završno stanje budžeta i brojači čvora. Vraća false ako je bilo prekršaja ili invarijante
/// sada ne važe.
bool IspisiZavrsnoStanje(Obrada* o, const Cvor* c)
{
    const bool invarijante = Obrada_ProveriInvarijante(o);
    printf("Stanje (kW):");
    IspisiKw("B", o->pod.budzet);
    IspisiKw("H", o->H);
    IspisiKw("U", o->U);
    IspisiKw("R", o->R);
    IspisiKw("W", o->W);
    printf("\n");
    const ObradaBrojaci& b = o->brojaci;
    printf("Zahteva: odobreno %llu, odbijeno %llu. Upita roditelju %llu, isteklih %llu. "
           "Gresaka protokola %llu, odbijenih registracija %llu.\n",
           static_cast<unsigned long long>(b.odobreno), static_cast<unsigned long long>(b.odbijeno),
           static_cast<unsigned long long>(b.upita),
           static_cast<unsigned long long>(b.isteklih_upita),
           static_cast<unsigned long long>(b.gresaka_protokola),
           static_cast<unsigned long long>(b.odbijenih_registracija));
    printf("Mreza: prihvaceno veza %lld, poruka primljeno %lld, predato za slanje %lld, prekida %lld, "
           "sporih klijenata %lld. Roditelj: %lld pokusaja, %lld povezivanja.\n",
           static_cast<long long>(c->mreza.prihvaceno), static_cast<long long>(c->mreza.primljeno),
           static_cast<long long>(c->slanje.poruka), static_cast<long long>(c->mreza.prekida),
           static_cast<long long>(c->slanje.prekinuto_sporih),
           static_cast<long long>(c->roditelj.pokusaja),
           static_cast<long long>(c->roditelj.povezivanja));
    printf("Prekrsaja: %llu, invarijante: %s\n", static_cast<unsigned long long>(b.prekrsaja),
           invarijante ? "vaze" : "NE VAZE");
    return b.prekrsaja == 0 && invarijante;
}

/// Upisuje trag u privremeni fajl pa ga tek posle uspešnog zatvaranja premešta na odredište.
/// Ako Windows prekine proces usred upisa (zatvaranje prozora daje oko 5 s), na odredištu ostaje
/// prethodni potpun fajl, a ne polovičan CSV.
bool SacuvajTrag(const Trag* t, uint32_t id, const char* putanja)
{
    char privremeni[sizeof(KonfigAgregatora::trag) + 8];
    const int n = snprintf(privremeni, sizeof(privremeni), "%s.upis", putanja);
    if (n < 0 || static_cast<size_t>(n) >= sizeof(privremeni)) {
        return false;
    }
    if (!Trag_Sacuvaj(t, id, privremeni)) {
        DeleteFileA(privremeni);
        return false;
    }
    if (!MoveFileExA(privremeni, putanja, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileA(privremeni);
        return false;
    }
    return true;
}

}  // namespace

int main(int argc, char** argv)
{
    // Bez baferisanja: i preusmeren izlaz (log u fajl) odmah sadrži svaku liniju, pa se ne gubi
    // ni kada se proces nasilno prekine.
    setvbuf(stdout, nullptr, _IONBF, 0);

    KonfigAgregatora k;
    char greska[256];
    if (!Konfig_Agregator(argc, argv, &k, greska, sizeof(greska))) {
        fprintf(stderr, "Greska: %s\n\n%s", greska, Konfig_Uputstvo("Agregator"));
        return 2;
    }
    if (!Soket_Pokreni()) {
        fprintf(stderr, "Greska: WSAStartup nije uspeo (%d)\n", WSAGetLastError());
        return 1;
    }
    g_stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    // Proces koji nas je pokrenuo može da prenese oznaku "ignoriši Ctrl+C" (nasleđuje se), pa
    // Ctrl+C ne bi stigao do rukovaoca. Ovim se vraća uobičajena obrada Ctrl+C.
    SetConsoleCtrlHandler(nullptr, FALSE);
    if (g_stop == nullptr || !SetConsoleCtrlHandler(KonzolniSignal, TRUE)) {
        fprintf(stderr, "Greska: rukovalac za Ctrl+C nije postavljen\n");
        ZatvoriStop();
        Soket_Zavrsi();
        return 1;
    }

    // Stanje budžeta je veliko i živi do kraja procesa, pa nije na steku glavne niti.
    static Obrada obrada;
    const bool sa_tragom = k.trag[0] != '\0';
    const ObradaPodesavanja op = {k.id, k.budzet, k.prag_viska_procenat,
                                  sa_tragom ? k.trag_najvise : 0};
    if (!Obrada_Inicijalizuj(&obrada, &op)) {
        fprintf(stderr, "Greska: nema memorije za stanje obrade%s\n",
                sa_tragom ? " (smanjiti --trag-najvise)" : "");
        SetConsoleCtrlHandler(KonzolniSignal, FALSE);
        ZatvoriStop();
        Soket_Zavrsi();
        return 1;
    }
    CvorPodesavanja pod = Cvor_Podrazumevano();
    pod.id = k.id;
    pod.budzet = k.budzet;
    pod.port = k.port;
    pod.roditelj = k.roditelj;
    pod.obrada = NitPraveObrade;
    pod.stanje_obrade = &obrada;

    int izlaz = 0;
    static Cvor cvor;
    if (!Cvor_Pokreni(&cvor, &pod, greska, sizeof(greska))) {
        fprintf(stderr, "Greska: %s\n", greska);
        izlaz = 1;
    } else {
        printf("Agregator %u slusa na portu %u (budzet %u.%03u kW, prag viska %u%%), "
               "roditelj %s:%u.\nq ili Ctrl+C za gasenje.\n",
               k.id, static_cast<unsigned>(cvor.port), k.budzet / 1000, k.budzet % 1000,
               k.prag_viska_procenat, k.roditelj.ip, static_cast<unsigned>(k.roditelj.port));
        CekajKraj();
        printf("Gasenje...\n");
        const ULONGLONG pocetak = GetTickCount64();
        Cvor_Zaustavi(&cvor);
        printf("Ugaseno za %llu ms.\n", GetTickCount64() - pocetak);
        if (!IspisiZavrsnoStanje(&obrada, &cvor)) {
            izlaz = 3;
        }
        if (sa_tragom) {
            if (SacuvajTrag(&obrada.trag, k.id, k.trag)) {
                printf("Trag: %u zahteva u %s", obrada.trag.broj, k.trag);
                if (obrada.trag.odbaceno > 0) {
                    printf(" (%u nije stalo, povecati --trag-najvise)", obrada.trag.odbaceno);
                }
                printf("\n");
            } else {
                fprintf(stderr, "Greska: trag %s nije upisan\n", k.trag);
                if (izlaz == 0) {
                    izlaz = 1;  // prekršaj (3) je važniji za skripte testova
                }
            }
        }
        InterlockedExchange(&g_ugaseno, 1);
    }
    Obrada_Oslobodi(&obrada);

    InterlockedExchange(&g_ugaseno, 1);
    SetConsoleCtrlHandler(KonzolniSignal, FALSE);
    ZatvoriStop();  // rukovalac je uklonjen, a sve niti koje koriste g_stop su završile
    Soket_Zavrsi();
    return izlaz;
}
