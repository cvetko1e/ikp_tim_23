#pragma once
/**
 * @file statistika.h
 * Raspodela kašnjenja za izveštaj Potrošača (K10): sortiranje bez STL-a i percentili.
 * Koristi se posle merenja, pa brzina nije presudna, ali sortiranje mora biti O(n log n),
 * jer stress test ima oko 10.000 uzoraka, a Potrošač dozvoljava i mnogo više.
 */

#include <stdint.h>

/// Sažetak niza uzoraka (npr. kašnjenja u mikrosekundama).
struct Raspodela {
    uint32_t broj;  ///< broj uzoraka; kada je 0, sva ostala polja su 0
    uint32_t min;
    uint32_t p50;
    uint32_t p95;
    uint32_t p99;
    uint32_t max;
    uint64_t zbir;  ///< zbir svih uzoraka; prosek = zbir / broj
};

/// Sortira niz rastuće, u mestu, bez dodatne memorije (heap sort), O(n log n).
/// Za n = 0 ili n = 1 ne radi ništa; `niz` sme biti nullptr kada je n = 0.
void Statistika_Sortiraj(uint32_t* niz, uint32_t n);

/// Percentil metodom najbližeg ranga nad RASTUĆE SORTIRANIM nizom: element sa indeksom
/// ceil(procenat * n / 100) - 1, a za procenat 0 prvi element. Procenat veći od 100 tretira
/// se kao 100. Za n = 0 vraća 0. Primer: n = 10, procenat 95 -> indeks 9; procenat 50 -> 4.
uint32_t Statistika_Percentil(const uint32_t* sortiran, uint32_t n, uint32_t procenat);

/// Sortira niz (menja redosled elemenata) i popunjava `r`: broj, min, p50, p95, p99, max i zbir.
/// Za n = 0 popunjava nule.
void Statistika_Raspodela(uint32_t* niz, uint32_t n, Raspodela* r);
