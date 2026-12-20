/**
 * @file test_statistika.cpp
 * Testovi sortiranja, percentila i raspodele kašnjenja (K10).
 */

#include "platforma.h"
#include "statistika.h"
#include "test_okvir.h"

/// Prazan niz sme biti nullptr i briše prethodnu raspodelu.
TEST(Statistika_PrazanNiz)
{
    Statistika_Sortiraj(nullptr, 0);
    PROVERI_JEDNAKO(0, Statistika_Percentil(nullptr, 0, 50));

    Raspodela r = {1, 2, 3, 4, 5, 6, 7};
    Statistika_Raspodela(nullptr, 0, &r);
    PROVERI_JEDNAKO(0, r.broj);
    PROVERI_JEDNAKO(0, r.min);
    PROVERI_JEDNAKO(0, r.p50);
    PROVERI_JEDNAKO(0, r.p95);
    PROVERI_JEDNAKO(0, r.p99);
    PROVERI_JEDNAKO(0, r.max);
    PROVERI_JEDNAKO(0, r.zbir);
}

/// Za jedan uzorak svi percentili daju isti rezultat.
TEST(Statistika_JedanUzorak)
{
    uint32_t niz[] = {42};
    Statistika_Sortiraj(niz, 1);
    PROVERI_JEDNAKO(42, niz[0]);
    for (uint32_t p = 0; p <= 100; ++p) {
        PROVERI_JEDNAKO(42, Statistika_Percentil(niz, 1, p));
    }

    Raspodela r;
    Statistika_Raspodela(niz, 1, &r);
    PROVERI_JEDNAKO(1, r.broj);
    PROVERI_JEDNAKO(42, r.min);
    PROVERI_JEDNAKO(42, r.p50);
    PROVERI_JEDNAKO(42, r.p95);
    PROVERI_JEDNAKO(42, r.p99);
    PROVERI_JEDNAKO(42, r.max);
    PROVERI_JEDNAKO(42, r.zbir);
}

/// Proverava već uređen niz, obrnut redosled i sve jednake elemente.
TEST(Statistika_UredjeniNizovi)
{
    uint32_t rastuci[] = {1, 2, 3, 4, 5, 6};
    uint32_t opadajuci[] = {6, 5, 4, 3, 2, 1};
    uint32_t jednaki[] = {7, 7, 7, 7, 7, 7};
    Statistika_Sortiraj(rastuci, 6);
    Statistika_Sortiraj(opadajuci, 6);
    Statistika_Sortiraj(jednaki, 6);
    for (uint32_t i = 0; i < 6; ++i) {
        PROVERI_JEDNAKO(i + 1, rastuci[i]);
        PROVERI_JEDNAKO(i + 1, opadajuci[i]);
        PROVERI_JEDNAKO(7, jednaki[i]);
    }
}

/// Duplikati na obe granice opsega daju zbir koji ne staje u uint32_t.
TEST(Statistika_DuplikatiIGranice)
{
    uint32_t niz[] = {0xFFFFFFFFu, 3, 0, 1, 0xFFFFFFFFu, 0, 3};
    const uint32_t ocekivano[] = {0, 0, 1, 3, 3, 0xFFFFFFFFu, 0xFFFFFFFFu};
    Raspodela r;
    Statistika_Raspodela(niz, 7, &r);
    for (uint32_t i = 0; i < 7; ++i) {
        PROVERI_JEDNAKO(ocekivano[i], niz[i]);
    }
    PROVERI_JEDNAKO(0, r.min);
    PROVERI_JEDNAKO(3, r.p50);
    PROVERI_JEDNAKO(0xFFFFFFFFu, r.max);
    PROVERI_JEDNAKO(2 * 0xFFFFFFFFull + 7, r.zbir);
}

/// Histogram proverava da je posle sortiranja sačuvan svaki primerak svake vrednosti.
TEST(Statistika_SlucajniNiz)
{
    const uint32_t n = 10000;
    uint32_t niz[n];
    uint32_t histogram[1024] = {};
    uint64_t zbir_pre = 0;
    uint32_t stanje = 23;
    for (uint32_t i = 0; i < n; ++i) {
        // Linearni kongruentni generator sa stalnim semenom, koristimo gornjih 10 bitova.
        stanje = 1664525u * stanje + 1013904223u;
        niz[i] = stanje >> 22;
        ++histogram[niz[i]];
        zbir_pre += niz[i];
    }

    Statistika_Sortiraj(niz, n);
    uint64_t zbir_posle = 0;
    for (uint32_t i = 0; i < n; ++i) {
        PROVERI(i == 0 || niz[i - 1] <= niz[i]);
        PROVERI(niz[i] < 1024);
        PROVERI(histogram[niz[i]] > 0);
        --histogram[niz[i]];
        zbir_posle += niz[i];
    }
    PROVERI_JEDNAKO(zbir_pre, zbir_posle);
    for (uint32_t broj : histogram) {
        PROVERI_JEDNAKO(0, broj);
    }
}

/// Najbliži rang se zaokružuje naviše, a procenat se ograničava na 100.
TEST(Statistika_NajbliziRang)
{
    uint32_t niz[1000];
    for (uint32_t i = 0; i < 1000; ++i) {
        niz[i] = i + 1;
    }
    PROVERI_JEDNAKO(1, Statistika_Percentil(niz, 10, 0));
    PROVERI_JEDNAKO(5, Statistika_Percentil(niz, 10, 50));
    PROVERI_JEDNAKO(6, Statistika_Percentil(niz, 10, 51));
    PROVERI_JEDNAKO(10, Statistika_Percentil(niz, 10, 95));
    PROVERI_JEDNAKO(10, Statistika_Percentil(niz, 10, 99));
    PROVERI_JEDNAKO(10, Statistika_Percentil(niz, 10, 100));
    PROVERI_JEDNAKO(10, Statistika_Percentil(niz, 10, 150));
    PROVERI_JEDNAKO(50, Statistika_Percentil(niz, 100, 50));
    PROVERI_JEDNAKO(95, Statistika_Percentil(niz, 100, 95));
    PROVERI_JEDNAKO(99, Statistika_Percentil(niz, 100, 99));
    PROVERI_JEDNAKO(500, Statistika_Percentil(niz, 1000, 50));
    PROVERI_JEDNAKO(950, Statistika_Percentil(niz, 1000, 95));
    PROVERI_JEDNAKO(990, Statistika_Percentil(niz, 1000, 99));
}

/// Proverava sva polja raspodele na nizu od 1000 do 1.
TEST(Statistika_RaspodelaHiljaduUzoraka)
{
    uint32_t niz[1000];
    for (uint32_t i = 0; i < 1000; ++i) {
        niz[i] = 1000 - i;
    }
    Raspodela r;
    Statistika_Raspodela(niz, 1000, &r);
    PROVERI_JEDNAKO(1000, r.broj);
    PROVERI_JEDNAKO(1, r.min);
    PROVERI_JEDNAKO(500, r.p50);
    PROVERI_JEDNAKO(950, r.p95);
    PROVERI_JEDNAKO(990, r.p99);
    PROVERI_JEDNAKO(1000, r.max);
    PROVERI_JEDNAKO(500500, r.zbir);
}
