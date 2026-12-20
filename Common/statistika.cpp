/**
 * @file statistika.cpp
 * Sortiranje uzoraka i računanje percentila za izveštaj Potrošača (K10).
 */

#include "platforma.h"
#include "statistika.h"

namespace {

/// Spušta koren niz granu većeg deteta dok ne obnovi poredak u podstablu.
void SpustiKoren(uint32_t* niz, uint32_t n, uint32_t koren)
{
    const uint32_t vrednost = niz[koren];
    // Samo prvih n / 2 čvorova ima decu, pa i indeks desnog deteta staje u uint32_t.
    while (koren < n / 2) {
        uint32_t dete = 2 * koren + 1;
        if (dete + 1 < n && niz[dete + 1] > niz[dete]) {
            ++dete;
        }
        if (vrednost >= niz[dete]) {
            break;
        }
        niz[koren] = niz[dete];
        koren = dete;
    }
    niz[koren] = vrednost;
}

}  // namespace

void Statistika_Sortiraj(uint32_t* niz, uint32_t n)
{
    // Uređujemo stablo odozdo nagore tako da je najveći element u korenu.
    for (uint32_t i = n / 2; i > 0; --i) {
        SpustiKoren(niz, n, i - 1);
    }
    // Svaki put najveći element prelazi na početak sortiranog dela na kraju niza.
    while (n > 1) {
        --n;
        const uint32_t najveci = niz[0];
        niz[0] = niz[n];
        niz[n] = najveci;
        SpustiKoren(niz, n, 0);
    }
}

uint32_t Statistika_Percentil(const uint32_t* sortiran, uint32_t n, uint32_t procenat)
{
    if (n == 0) {
        return 0;
    }
    if (procenat == 0) {
        return sortiran[0];
    }
    if (procenat > 100) {
        procenat = 100;
    }
    const uint64_t rang = (static_cast<uint64_t>(procenat) * n + 99) / 100;
    return sortiran[rang - 1];
}

void Statistika_Raspodela(uint32_t* niz, uint32_t n, Raspodela* r)
{
    *r = {};
    if (n == 0) {
        return;
    }
    Statistika_Sortiraj(niz, n);
    r->broj = n;
    r->min = niz[0];
    r->p50 = Statistika_Percentil(niz, n, 50);
    r->p95 = Statistika_Percentil(niz, n, 95);
    r->p99 = Statistika_Percentil(niz, n, 99);
    r->max = niz[n - 1];
    for (uint32_t i = 0; i < n; ++i) {
        r->zbir += niz[i];
    }
}
