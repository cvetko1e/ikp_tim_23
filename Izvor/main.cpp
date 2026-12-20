/**
 * @file main.cpp
 * Izvor (Data destination): glavna nit (A6). Učitava konfiguraciju, pokreće T_prijem i T_ispis
 * (Izvor_Pokreni), čeka q ili Ctrl+C i uredno gasi Izvor (Izvor_Zaustavi), pa WSACleanup.
 */

#include "izvor.h"
#include "konfig.h"

#include <conio.h>
#include <stdio.h>

namespace {

/// Postavlja ga Ctrl+C (ili zatvaranje konzole); glavna nit tada počinje gašenje. Pravi ga i
/// zatvara glavna nit.
HANDLE g_kraj = nullptr;

/// Štiti g_kraj: rukovalac koji je već pokrenut radi i posle svog uklanjanja, pa ne sme da koristi
/// zatvoren handle.
SRWLOCK g_brava = SRWLOCK_INIT;

/// 1 kada glavna nit završi Izvor_Zaustavi (za CTRL_CLOSE_EVENT).
volatile LONG g_ugaseno = 0;

/// Traži kraj rada, ako glavna nit već nije zatvorila g_kraj.
void ZatraziKraj()
{
    AcquireSRWLockExclusive(&g_brava);
    if (g_kraj != nullptr) {
        SetEvent(g_kraj);
    }
    ReleaseSRWLockExclusive(&g_brava);
}

/// Zatvara g_kraj. Posle toga ZatraziKraj nema dejstvo.
void ZatvoriKraj()
{
    AcquireSRWLockExclusive(&g_brava);
    if (g_kraj != nullptr) {
        CloseHandle(g_kraj);
        g_kraj = nullptr;
    }
    ReleaseSRWLockExclusive(&g_brava);
}

/// Rukovalac konzolnih signala. Radi u posebnoj niti koju pravi Windows, pa samo postavlja event.
/// Pri zatvaranju prozora Windows prekida proces čim se rukovalac vrati, pa on tada čeka da glavna
/// nit završi uredno gašenje (Windows daje oko 5 s).
BOOL WINAPI KonzolniSignal(DWORD signal)
{
    if (signal != CTRL_C_EVENT && signal != CTRL_BREAK_EVENT && signal != CTRL_CLOSE_EVENT) {
        return FALSE;
    }
    ZatraziKraj();
    if (signal == CTRL_CLOSE_EVENT) {
        const ULONGLONG rok = GetTickCount64() + 4500;
        while (InterlockedCompareExchange(&g_ugaseno, 0, 0) == 0 && GetTickCount64() < rok) {
            Sleep(20);
        }
    }
    return TRUE;
}

/// Čeka q (ili Q) sa tastature ili Ctrl+C.
void CekajKraj()
{
    while (WaitForSingleObject(g_kraj, 100) != WAIT_OBJECT_0) {
        while (_kbhit()) {
            const int znak = _getch();
            if (znak == 0 || znak == 0xE0) {
                _getch();  // prošireni taster (npr. Page Down = 0xE0 'Q'): drugi bajt nije znak
            } else if (znak == 'q' || znak == 'Q') {
                return;
            }
        }
    }
}

/// Ispisuje prikaz stabla na konzolu. Poziva je T_ispis.
void NaKonzolu(const char* tekst, void*)
{
    printf("%s\n", tekst);
}

/// Pokreće Izvor, čeka kraj rada i gasi ga. Vraća izlazni kod programa.
int Radi(const KonfigIzvora* k)
{
    const IzvorPodesavanja pod = {k->port,        k->ukupno, k->kasnjenje_ms,
                                  IZVOR_ISPIS_MS, NaKonzolu, nullptr};
    char greska[256];
    Izvor izvor;
    if (!Izvor_Pokreni(&izvor, &pod, greska, sizeof(greska))) {
        fprintf(stderr, "Greska: %s\n", greska);
        return 1;
    }
    printf("Izvor slusa na portu %u, ukupno %u.%03u kW, kasnjenje odgovora %u ms. "
           "q ili Ctrl+C za gasenje.\n",
           static_cast<unsigned>(izvor.port), k->ukupno / 1000, k->ukupno % 1000, k->kasnjenje_ms);
    CekajKraj();

    const ULONGLONG pocetak = GetTickCount64();
    Izvor_Zaustavi(&izvor);
    InterlockedExchange(&g_ugaseno, 1);
    const IzvorBrojaci* b = &izvor.brojaci;
    printf("Ugaseno za %llu ms. Odobreno %llu, odbijeno %llu, prekida korena %llu, odbijenih "
           "registracija %llu, gresaka protokola %llu, prekrsaja budzeta %llu.\n",
           static_cast<unsigned long long>(GetTickCount64() - pocetak),
           static_cast<unsigned long long>(b->odobreno),
           static_cast<unsigned long long>(b->odbijeno),
           static_cast<unsigned long long>(b->prekida),
           static_cast<unsigned long long>(b->odbijenih_registracija),
           static_cast<unsigned long long>(b->gresaka_protokola),
           static_cast<unsigned long long>(b->prekrsaja));
    return 0;
}

}  // namespace

int main(int argc, char** argv)
{
    // Bez baferisanja: i preusmeren izlaz odmah sadrži svaki ispis.
    setvbuf(stdout, nullptr, _IONBF, 0);

    KonfigIzvora k;
    char greska[256];
    if (!Konfig_Izvor(argc, argv, &k, greska, sizeof(greska))) {
        fprintf(stderr, "Greska: %s\n\n%s", greska, Konfig_Uputstvo("Izvor"));
        return 2;
    }
    if (!Soket_Pokreni()) {
        fprintf(stderr, "Greska: WSAStartup nije uspeo (%d)\n", WSAGetLastError());
        return 1;
    }

    int izlaz = 1;
    g_kraj = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    // Proces koji nas je pokrenuo može da prenese oznaku "ignoriši Ctrl+C". Prvi poziv je uklanja.
    SetConsoleCtrlHandler(nullptr, FALSE);
    if (g_kraj != nullptr && SetConsoleCtrlHandler(KonzolniSignal, TRUE)) {
        izlaz = Radi(&k);
        InterlockedExchange(&g_ugaseno, 1);
        SetConsoleCtrlHandler(KonzolniSignal, FALSE);
    } else {
        fprintf(stderr, "Greska: rukovalac za Ctrl+C nije postavljen\n");
    }
    ZatvoriKraj();
    Soket_Zavrsi();
    return izlaz;
}
