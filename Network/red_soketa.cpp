/**
 * @file red_soketa.cpp
 * Zaštićen red novih veza (K7). Opis je u red_soketa.h.
 */

#include "red_soketa.h"

#include <stdlib.h>

/// Računa indeks u zaključanom redu bez prekoračenja pri sabiranju.
static uint32_t Indeks(const RedSoketa* r, uint32_t pomeraj)
{
    const uint32_t do_kraja = r->kapacitet - r->glava;
    return pomeraj < do_kraja ? r->glava + pomeraj : pomeraj - do_kraja;
}

bool RedSoketa_Inicijalizuj(RedSoketa* r, uint32_t kapacitet)
{
    *r = {};
    if (kapacitet == 0) {
        return false;
    }
    NovaVeza* niz = static_cast<NovaVeza*>(calloc(kapacitet, sizeof(NovaVeza)));
    if (niz == nullptr) {
        return false;
    }
    if (!InitializeCriticalSectionEx(&r->cs, 0, 0)) {
        free(niz);
        return false;
    }
    r->niz = niz;
    r->kapacitet = kapacitet;
    return true;
}

void RedSoketa_Oslobodi(RedSoketa* r)
{
    if (r->niz == nullptr) {
        return;
    }
    DeleteCriticalSection(&r->cs);
    free(r->niz);
    *r = {};
}

bool RedSoketa_Stavi(RedSoketa* r, const NovaVeza* v)
{
    EnterCriticalSection(&r->cs);
    const bool upis = !r->zatvoren && r->broj < r->kapacitet;
    if (upis) {
        r->niz[Indeks(r, r->broj)] = *v;
        ++r->broj;
    }
    LeaveCriticalSection(&r->cs);
    return upis;
}

bool RedSoketa_Uzmi(RedSoketa* r, NovaVeza* v)
{
    EnterCriticalSection(&r->cs);
    const bool ima_veza = r->broj != 0;
    if (ima_veza) {
        *v = r->niz[r->glava];
        r->glava = Indeks(r, 1);
        --r->broj;
    }
    LeaveCriticalSection(&r->cs);
    return ima_veza;
}

void RedSoketa_Zatvori(RedSoketa* r)
{
    EnterCriticalSection(&r->cs);
    r->zatvoren = true;
    LeaveCriticalSection(&r->cs);
}

uint32_t RedSoketa_Broj(RedSoketa* r)
{
    EnterCriticalSection(&r->cs);
    const uint32_t broj = r->broj;
    LeaveCriticalSection(&r->cs);
    return broj;
}
