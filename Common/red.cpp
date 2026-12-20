#include "platforma.h"

#include "red.h"

#include <stdlib.h>

/// Vraća indeks u zaključanom redu za pomeraj od glave do kraja reda.
static uint32_t Indeks(const Red* red, uint32_t pomeraj)
{
    const uint32_t do_kraja = red->kapacitet - red->glava;
    return pomeraj < do_kraja ? red->glava + pomeraj : pomeraj - do_kraja;
}

/// Pod zaključavanjem udvostručuje broj mesta za obične poruke, do zadatog maksimuma.
/// Ako alokacija ne uspe, vraća false i ostavlja stari niz netaknut.
static bool Prosiri(Red* red)
{
    const uint32_t mesta = red->kapacitet - 1;
    const uint32_t nova_mesta = mesta > red->max_kapacitet / 2 ? red->max_kapacitet : mesta * 2;
    const uint32_t novi_kapacitet = nova_mesta + 1;  // Rezerva za SHUTDOWN.
    Poruka* novi = static_cast<Poruka*>(calloc(novi_kapacitet, sizeof(Poruka)));
    if (novi == nullptr) {
        return false;
    }

    for (uint32_t i = 0; i < red->broj; ++i) {
        novi[i] = red->niz[Indeks(red, i)];
    }
    free(red->niz);
    red->niz = novi;
    red->kapacitet = novi_kapacitet;
    red->glava = 0;
    return true;
}

/// Dodaje kopiju na kraj zaključanog reda kada je mesto već obezbeđeno.
static void Dodaj(Red* red, const Poruka& p)
{
    red->niz[Indeks(red, red->broj)] = p;
    ++red->broj;
}

/// Zatvara red i budi obe grupe niti dok pozivalac drži kritičnu sekciju.
static void ZatvoriIBudiSve(Red* red)
{
    red->zatvoren = true;
    WakeAllConditionVariable(&red->nije_prazan);
    WakeAllConditionVariable(&red->nije_pun);
}

bool Red_Inicijalizuj(Red* red, uint32_t pocetni_kapacitet, uint32_t max_kapacitet)
{
    *red = {};
    // U uint32_t mora da stane i rezervisano mesto za SHUTDOWN.
    if (pocetni_kapacitet == 0 || pocetni_kapacitet > max_kapacitet || max_kapacitet == UINT32_MAX) {
        return false;
    }

    const uint32_t kapacitet = pocetni_kapacitet + 1;
    red->niz = static_cast<Poruka*>(calloc(kapacitet, sizeof(Poruka)));
    if (red->niz == nullptr) {
        return false;
    }
    red->kapacitet = kapacitet;
    red->max_kapacitet = max_kapacitet;
    InitializeCriticalSection(&red->cs);
    InitializeConditionVariable(&red->nije_prazan);
    InitializeConditionVariable(&red->nije_pun);
    return true;
}

void Red_Oslobodi(Red* red)
{
    if (red->niz == nullptr) {
        return;  // red nije inicijalizovan ili je već oslobođen
    }
    DeleteCriticalSection(&red->cs);
    free(red->niz);
    *red = {};
}

bool Red_Stavi(Red* red, const Poruka* p)
{
    EnterCriticalSection(&red->cs);
    while (!red->zatvoren && red->broj == red->max_kapacitet) {
        SleepConditionVariableCS(&red->nije_pun, &red->cs, INFINITE);
    }

    if (red->zatvoren || (red->broj == red->kapacitet - 1 && !Prosiri(red))) {
        LeaveCriticalSection(&red->cs);
        return false;
    }

    Dodaj(red, *p);
    WakeConditionVariable(&red->nije_prazan);
    LeaveCriticalSection(&red->cs);
    return true;
}

IshodReda Red_Uzmi(Red* red, Poruka* p, DWORD timeout_ms)
{
    const ULONGLONG rok = timeout_ms == INFINITE ? 0 : GetTickCount64() + timeout_ms;
    EnterCriticalSection(&red->cs);
    while (red->broj == 0 && !red->zatvoren) {
        DWORD preostalo = INFINITE;
        if (timeout_ms != INFINITE) {
            const ULONGLONG sada = GetTickCount64();
            if (sada >= rok) {
                LeaveCriticalSection(&red->cs);
                return IshodReda::Isteklo;
            }
            preostalo = static_cast<DWORD>(rok - sada);
        }
        SleepConditionVariableCS(&red->nije_prazan, &red->cs, preostalo);
    }

    if (red->broj == 0) {
        LeaveCriticalSection(&red->cs);
        return IshodReda::Zatvoreno;
    }

    *p = red->niz[red->glava];
    red->glava = Indeks(red, 1);
    --red->broj;
    WakeConditionVariable(&red->nije_pun);
    LeaveCriticalSection(&red->cs);
    return IshodReda::Preuzeto;
}

void Red_Zatvori(Red* red)
{
    EnterCriticalSection(&red->cs);
    ZatvoriIBudiSve(red);
    LeaveCriticalSection(&red->cs);
}

bool Red_ZavrsiUlaz(Red* red)
{
    EnterCriticalSection(&red->cs);
    if (red->zatvoren) {
        LeaveCriticalSection(&red->cs);
        return false;
    }

    Dodaj(red, Poruka_Napravi(TipPoruke::SHUTDOWN));
    ZatvoriIBudiSve(red);
    LeaveCriticalSection(&red->cs);
    return true;
}

uint32_t Red_Broj(Red* red)
{
    EnterCriticalSection(&red->cs);
    const uint32_t broj = red->broj;
    LeaveCriticalSection(&red->cs);
    return broj;
}

bool Red_JeZatvoren(Red* red)
{
    EnterCriticalSection(&red->cs);
    const bool zatvoren = red->zatvoren;
    LeaveCriticalSection(&red->cs);
    return zatvoren;
}
