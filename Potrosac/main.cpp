/**
 * @file main.cpp
 * Potrošač (simulator uređaja): glavna nit (K10). Pravi po jednu nit T_uredjaj za svaki uređaj,
 * čeka da se svi registruju (ili odustanu), pa ih pušta istovremeno preko zajedničkog start
 * event-a. Zatim čeka niti u grupama do 64 (WaitForMultipleObjects ne prima više), sabira
 * statistiku, ispisuje izveštaj i upisuje CSV. Na q ili Ctrl+C postavlja stop event: uređaji ne
 * šalju nove zahteve, prekidaju čekanje i zatvaraju sokete (DIZAJN, Uredno gašenje).
 *
 * Uz --krugova N ceo test se ponavlja u istom procesu, a uz --pauza glavna nit posle svakog
 * kruga, kada je sve oslobođeno, čeka Enter. Tako se UMDH snimci prave u uporedivim fazama
 * istog živog procesa (PODELA_RADA T3).
 *
 * Izlazni kod je 0 samo kada svaki krug prođe proveru (Izvestaj_Prolazi, a uz --spor da je
 * agregator odvojio svaki uređaj), pa skripte testova mogu da ga koriste.
 */

#include "izvestaj.h"
#include "konstante.h"
#include "soketi.h"
#include "uredjaj.h"

#include <conio.h>
#include <stdio.h>
#include <stdlib.h>

namespace {

/// Ispod ovoliko zahteva po uredjaju spor klijent obično nije odvojen (uredjaj.h, izmereno).
constexpr uint32_t SPOR_NAJMANJE_ZAHTEVA = 6000;

/// Postavlja ga Ctrl+C, q ili zatvaranje konzole; uređaji tada prestaju sa radom.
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

/// 1 kada glavna nit završi gašenje (za CTRL_CLOSE_EVENT).
volatile LONG g_ugaseno = 0;

/// Rukovalac konzolnih signala (isto kao u Agregatoru): samo postavlja event. Pri zatvaranju
/// prozora čeka da glavna nit završi, jer Windows prekida proces čim se rukovalac vrati.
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

bool Zaustavljen()
{
    return WaitForSingleObject(g_stop, 0) == WAIT_OBJECT_0;
}

/// Čita pritisnute tastere bez čekanja. Na q postavlja stop. Vraća true ako je pritisnut Enter.
bool ProveriTastaturu()
{
    bool enter = false;
    while (_kbhit()) {
        const int znak = _getch();
        if (znak == 0 || znak == 0xE0) {
            _getch();  // prošireni taster: drugi bajt nije znak
            continue;
        }
        if (znak == 'q' || znak == 'Q') {
            ZatraziStop();
        } else if (znak == '\r') {
            enter = true;
        }
    }
    return enter;
}

/// Čeka Enter (vraća true) ili q / Ctrl+C (vraća false).
bool CekajEnter()
{
    for (;;) {
        if (ProveriTastaturu()) {
            return true;
        }
        if (WaitForSingleObject(g_stop, 50) == WAIT_OBJECT_0) {
            return false;
        }
    }
}

/// Čeka sve pokrenute niti uređaja u grupama do 64 i usput prati tastaturu.
void SacekajNiti(Uredjaj* u, uint32_t n)
{
    HANDLE grupa[MAXIMUM_WAIT_OBJECTS];
    for (uint32_t i = 0; i < n;) {
        DWORD broj = 0;
        while (i < n && broj < MAXIMUM_WAIT_OBJECTS) {
            if (u[i].nit != nullptr) {
                grupa[broj++] = u[i].nit;
            }
            ++i;
        }
        while (broj > 0) {
            const DWORD r = WaitForMultipleObjects(broj, grupa, TRUE, 100);
            if (r != WAIT_TIMEOUT) {
                break;  // sve niti grupe su završile (ili greška; Uredjaj_Sacekaj čeka svaku)
            }
            ProveriTastaturu();
        }
    }
}

/// Spor klijent (T4-K1) uspeva kada agregator odvoji svaki uređaj: tada je kod uređaja bar
/// jednom pukla registrovana veza. Ispisuje red sa ishodom i vraća da li je tako.
bool ProveriSporog(const Uredjaj* u, uint32_t n)
{
    uint32_t odvojenih = 0;
    for (uint32_t i = 0; i < n; ++i) {
        if (u[i].stat.prekida_veze > 0) {
            ++odvojenih;
        }
    }
    const bool prolazi = n > 0 && odvojenih == n;
    printf("Spor klijent: agregator je prekinuo vezu kod %u od %u uredjaja: %s\n", odvojenih, n,
           prolazi ? "DA" : "NE");
    return prolazi;
}

/// Jedan krug testa. Vraća false pri grešci zbog koje dalji krugovi nemaju smisla.
/// U *prosao upisuje ishod provere kruga (vidi Izvestaj_Prolazi i ProveriSporog).
bool Krug(const KonfigPotrosaca* k, uint32_t krug, bool* prosao)
{
    *prosao = false;
    const uint32_t n = k->broj_uredjaja;
    Uredjaj* uredjaji = static_cast<Uredjaj*>(calloc(n, sizeof(Uredjaj)));
    HANDLE start = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (uredjaji == nullptr || start == nullptr) {
        fprintf(stderr, "Greska: nema memorije za %u uredjaja\n", n);
        free(uredjaji);
        if (start != nullptr) {
            CloseHandle(start);
        }
        return false;
    }

    volatile LONG spremnih = 0;
    volatile LONG registrovanih = 0;
    UredjajPodesavanja pod = Uredjaj_Podrazumevano();
    pod.zahteva = k->zahteva_po_uredjaju;
    pod.snaga_min = k->snaga_min;
    pod.snaga_max = k->snaga_max;
    pod.zadrzavanje_ms = k->zadrzavanje_ms;
    pod.rok_ms = k->rok_ms;
    pod.cekanje_ms = k->rok_ms + Konst::MARGINA_MS;
    pod.spor = k->spor_klijent;
    pod.spor_ms = k->spor_ms;
    pod.krug = krug;
    pod.start = start;
    pod.stop = g_stop;
    pod.spremnih = &spremnih;
    pod.registrovanih = &registrovanih;

    // Uz --agregator2 prva polovina uređaja ide na prvu granu, a ostali na drugu (T1).
    const uint32_t na_prvoj = k->ima_agregator2 ? (n + 1) / 2 : n;
    bool ok = true;
    uint32_t pripremljeno = 0;
    for (; pripremljeno < n; ++pripremljeno) {
        const AdresaIpPort* adresa = pripremljeno < na_prvoj ? &k->agregator : &k->agregator2;
        if (!Uredjaj_Inicijalizuj(&uredjaji[pripremljeno], &pod, adresa,
                                  k->prvi_id + pripremljeno)) {
            fprintf(stderr, "Greska: nema memorije za zapise uredjaja %u\n",
                    k->prvi_id + pripremljeno);
            ok = false;
            break;
        }
    }

    if (ok) {
        printf("Krug %u: povezivanje i registracija %u uredjaja...\n", krug, n);
        uint32_t bez_niti = 0;
        for (uint32_t i = 0; i < n; ++i) {
            if (!Uredjaj_Pokreni(&uredjaji[i])) {
                InterlockedIncrement(&spremnih);  // nit koja ne postoji neće sama javiti
                ++bez_niti;
            }
        }
        if (bez_niti > 0) {
            fprintf(stderr, "Upozorenje: %u niti uredjaja nije pokrenuto\n", bez_niti);
        }
        while (static_cast<uint32_t>(InterlockedCompareExchange(&spremnih, 0, 0)) < n &&
               !Zaustavljen()) {
            ProveriTastaturu();
            WaitForSingleObject(g_stop, 20);
        }
        const LONG reg = InterlockedCompareExchange(&registrovanih, 0, 0);
        printf("Registrovano %ld od %u uredjaja. Pocetak zahteva%s.\n", reg, n,
               k->spor_klijent ? " (spor klijent)" : "");

        const uint64_t pocetak = GetTickCount64();
        SetEvent(start);
        SacekajNiti(uredjaji, n);
        const uint64_t trajanje = GetTickCount64() - pocetak;
        for (uint32_t i = 0; i < n; ++i) {
            Uredjaj_Sacekaj(&uredjaji[i]);
        }

        ZbirPotrosaca zbir;
        if (!Izvestaj_Saberi(uredjaji, n, &zbir)) {
            fprintf(stderr, "Upozorenje: nema memorije za raspodelu kasnjenja\n");
        }
        printf("\n== Krug %u%s ==\n", krug, Zaustavljen() ? " (prekinut)" : "");
        Izvestaj_Ispisi(stdout, &zbir, trajanje);
        // Sporom klijentu agregator namerno prekida vezu, pa T1 provera tada ne može da prođe.
        *prosao = k->spor_klijent ? ProveriSporog(uredjaji, n) : Izvestaj_Prolazi(&zbir);
        if (!k->spor_klijent && zbir.ukupno.poslato > 0 && zbir.ukupno.odobreno == 0) {
            // Provera gleda samo doslednost odgovora; ovo obično znači da stablo nema Izvor.
            printf("Upozorenje: nijedan zahtev nije odobren (da li stablo ima Izvor i budzet?)\n");
        }
        if (k->csv[0] != '\0') {
            if (Izvestaj_UpisiCsv(k->csv, krug, uredjaji, n, krug > 1)) {
                printf("CSV: %s\n", k->csv);
            } else {
                fprintf(stderr, "Greska: CSV %s nije upisan\n", k->csv);
            }
        }
    }

    for (uint32_t i = 0; i < pripremljeno; ++i) {
        Uredjaj_Oslobodi(&uredjaji[i]);
    }
    free(uredjaji);
    CloseHandle(start);
    return ok;
}

}  // namespace

int main(int argc, char** argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);

    KonfigPotrosaca k;
    char greska[256];
    if (!Konfig_Potrosac(argc, argv, &k, greska, sizeof(greska))) {
        fprintf(stderr, "Greska: %s\n\n%s", greska, Konfig_Uputstvo("Potrosac"));
        return 2;
    }
    if (!Soket_Pokreni()) {
        fprintf(stderr, "Greska: WSAStartup nije uspeo (%d)\n", WSAGetLastError());
        return 1;
    }
    g_stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    SetConsoleCtrlHandler(nullptr, FALSE);  // vraća Ctrl+C ako ga je roditeljski proces isključio
    if (g_stop == nullptr || !SetConsoleCtrlHandler(KonzolniSignal, TRUE)) {
        fprintf(stderr, "Greska: rukovalac za Ctrl+C nije postavljen\n");
        ZatvoriStop();
        Soket_Zavrsi();
        return 1;
    }

    printf("Potrosac: uredjaji %u-%u na %s:%u", k.prvi_id, k.prvi_id + k.broj_uredjaja - 1,
           k.agregator.ip, static_cast<unsigned>(k.agregator.port));
    if (k.ima_agregator2) {
        printf(" i %s:%u", k.agregator2.ip, static_cast<unsigned>(k.agregator2.port));
    }
    printf(", %u zahteva po uredjaju, %u.%03u-%u.%03u kW, zadrzavanje %u ms, rok %u ms, "
           "krugova %u.\nq ili Ctrl+C za prekid.\n",
           k.zahteva_po_uredjaju, k.snaga_min / 1000, k.snaga_min % 1000, k.snaga_max / 1000,
           k.snaga_max % 1000, k.zadrzavanje_ms, k.rok_ms, k.krugova);
    if (k.spor_klijent && k.zahteva_po_uredjaju < SPOR_NAJMANJE_ZAHTEVA) {
        printf("Upozorenje: uz manje od %u zahteva po uredjaju neprocitani odgovori obicno stanu "
               "u kernel, pa agregator ne odvaja sporog klijenta.\n", SPOR_NAJMANJE_ZAHTEVA);
    }

    // Izlazni kod: 0 svi krugovi su prošli proveru, 1 greška, 2 pogrešni argumenti,
    // 3 bar jedan krug nije prošao proveru ili nisu urađeni svi krugovi (q ili Ctrl+C).
    int izlaz = 0;
    uint32_t zavrsenih = 0;
    for (uint32_t krug = 1; krug <= k.krugova && !Zaustavljen(); ++krug) {
        bool prosao = false;
        if (!Krug(&k, krug, &prosao)) {
            izlaz = 1;
            break;
        }
        ++zavrsenih;
        if (!prosao) {
            izlaz = 3;
        }
        if (k.pauza && !Zaustavljen()) {
            printf("Krug %u je gotov i sve je oslobodjeno. Enter za %s, q za kraj.\n", krug,
                   krug < k.krugova ? "sledeci krug" : "izlaz");
            if (!CekajEnter()) {
                break;
            }
        }
    }
    if (izlaz == 0 && zavrsenih < k.krugova) {
        izlaz = 3;
    }
    printf("Izlazni kod: %d\n", izlaz);

    InterlockedExchange(&g_ugaseno, 1);
    SetConsoleCtrlHandler(KonzolniSignal, FALSE);
    ZatvoriStop();  // rukovalac je uklonjen, a sve niti koje koriste g_stop su završile
    Soket_Zavrsi();
    return izlaz;
}
