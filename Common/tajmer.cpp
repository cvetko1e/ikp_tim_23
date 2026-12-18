/**
 * @file tajmer.cpp
 * T_tajmer (K9) šalje TICK po stalnom rasporedu iz tajmer.h.
 */

#include "tajmer.h"

#include <process.h>
#include <string.h>

/// Čeka sledeći termin ili gašenje. Posle čekanja na pun red preskače propuštene termine.
static unsigned __stdcall Tajmer_Petlja(void* arg)
{
    Tajmer* t = static_cast<Tajmer*>(arg);
    const uint64_t perioda = t->perioda_ms;
    uint64_t sledeci = GetTickCount64() + perioda;
    for (;;) {
        const uint64_t sada = GetTickCount64();
        const DWORD cekanje = sledeci > sada ? static_cast<DWORD>(sledeci - sada) : 0;
        // Najveća uint32_t perioda ima istu vrednost kao INFINITE.
        if (WaitForSingleObject(t->stop, cekanje == INFINITE ? INFINITE - 1 : cekanje) != WAIT_TIMEOUT) {
            break;
        }
        Poruka p = Poruka_Napravi(TipPoruke::TICK);
        p.vreme_prijema_ms = GetTickCount64();
        if (p.vreme_prijema_ms < sledeci) {
            continue;
        }
        if (Red_Stavi(t->ulaz, &p)) {
            InterlockedIncrement64(&t->poslato);
        } else if (Red_JeZatvoren(t->ulaz)) {
            break;
        } else {
            InterlockedIncrement64(&t->propusteno);
        }

        sledeci += perioda;
        const uint64_t posle_upisa = GetTickCount64();
        if (posle_upisa > sledeci) {
            const uint64_t preskoci = (posle_upisa - sledeci) / perioda + 1;
            InterlockedExchangeAdd64(&t->propusteno, static_cast<LONG64>(preskoci));
            sledeci += preskoci * perioda;
        }
    }
    return 0;
}

bool Tajmer_Pokreni(Tajmer* t, Red* ulaz, uint32_t perioda_ms)
{
    if (t == nullptr) {
        return false;
    }
    memset(t, 0, sizeof(Tajmer));
    if (ulaz == nullptr || perioda_ms == 0) {
        return false;
    }
    t->ulaz = ulaz;
    t->perioda_ms = perioda_ms;
    t->stop = CreateEvent(nullptr, TRUE, FALSE, nullptr);
    if (t->stop == nullptr) {
        return false;
    }
    const uintptr_t h = _beginthreadex(nullptr, 0, Tajmer_Petlja, t, 0, nullptr);
    if (h == 0) {
        CloseHandle(t->stop);
        t->stop = nullptr;
        return false;
    }
    t->nit = reinterpret_cast<HANDLE>(h);
    t->pokrenut = true;
    return true;
}

void Tajmer_Zaustavi(Tajmer* t)
{
    if (t == nullptr || !t->pokrenut) {
        return;
    }
    SetEvent(t->stop);
    WaitForSingleObject(t->nit, INFINITE);
    CloseHandle(t->nit);
    CloseHandle(t->stop);
    t->nit = nullptr;
    t->stop = nullptr;
    t->pokrenut = false;
}

uint64_t Tajmer_Poslato(Tajmer* t)
{
    return static_cast<uint64_t>(InterlockedCompareExchange64(&t->poslato, 0, 0));
}
