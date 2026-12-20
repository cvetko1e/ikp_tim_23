/**
 * @file main.cpp
 * Agregator: glavna nit (K9). Učitava konfiguraciju, pokreće sve niti čvora (Cvor_Pokreni),
 * čeka q ili Ctrl+C i uredno gasi čvor po PODELA_RADA 5.5 (Cvor_Zaustavi), pa WSACleanup.
 *
 * T_obrada je za sada privremena (privremena_obrada.h): radi samo sa vezama, bez budžeta.
 * Kada Aleksina obrada (A4, A5) stigne, ovde se menja samo CvorPodesavanja::obrada i stanje.
 */

#include "cvor.h"
#include "privremena_obrada.h"
#include "soketi.h"

#include <conio.h>
#include <stdio.h>

namespace {

/// Postavlja ga Ctrl+C (ili zatvaranje konzole); glavna nit tada počinje gašenje.
HANDLE g_stop = nullptr;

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
        SetEvent(g_stop);
        return TRUE;
    case CTRL_CLOSE_EVENT: {
        SetEvent(g_stop);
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
        if (g_stop != nullptr) {
            CloseHandle(g_stop);
        }
        Soket_Zavrsi();
        return 1;
    }

    PrivremenaObrada obrada;
    PrivremenaObrada_Inicijalizuj(&obrada, true);
    CvorPodesavanja pod = Cvor_Podrazumevano();
    pod.id = k.id;
    pod.budzet = k.budzet;
    pod.port = k.port;
    pod.roditelj = k.roditelj;
    pod.obrada = PrivremenaObrada_Petlja;
    pod.stanje_obrade = &obrada;

    int izlaz = 0;
    Cvor cvor;
    if (!Cvor_Pokreni(&cvor, &pod, greska, sizeof(greska))) {
        fprintf(stderr, "Greska: %s\n", greska);
        izlaz = 1;
    } else {
        printf("Agregator %u slusa na portu %u (budzet %u.%03u kW), roditelj %s:%u.\n"
               "Privremena obrada: samo veze, bez budzeta. q ili Ctrl+C za gasenje.\n",
               k.id, static_cast<unsigned>(cvor.port), k.budzet / 1000, k.budzet % 1000,
               k.roditelj.ip, static_cast<unsigned>(k.roditelj.port));
        CekajKraj();
        printf("Gasenje...\n");
        const ULONGLONG pocetak = GetTickCount64();
        Cvor_Zaustavi(&cvor);
        InterlockedExchange(&g_ugaseno, 1);
        printf("Ugaseno za %llu ms. Roditelj: %lld registracija, %lld prekida. Deca: %lld "
               "registracija, %lld prekida. TICK: %lld.\n",
               GetTickCount64() - pocetak, static_cast<long long>(obrada.roditelj_ack),
               static_cast<long long>(obrada.roditelj_prekida),
               static_cast<long long>(obrada.dece_registrovano),
               static_cast<long long>(obrada.dece_prekida), static_cast<long long>(obrada.tickova));
    }

    InterlockedExchange(&g_ugaseno, 1);
    SetConsoleCtrlHandler(KonzolniSignal, FALSE);
    // g_stop se namerno ne zatvara: rukovalac koji je baš pokrenut mogao bi da pozove SetEvent
    // nad zatvorenim (ili ponovo dodeljenim) handle-om. Proces se odmah završava.
    Soket_Zavrsi();
    return izlaz;
}
