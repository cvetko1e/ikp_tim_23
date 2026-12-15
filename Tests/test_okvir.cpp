#include "platforma.h"

#include "test_okvir.h"

#include <stdio.h>
#include <string.h>

static TestRegistracija* g_prvi      = nullptr;
static TestRegistracija* g_poslednji = nullptr;
static volatile LONG     g_neuspesi  = 0;  ///< neuspesi u tekućem testu

TestRegistracija::TestRegistracija(const char* ime_testa, TestFunkcija f, const char* fajl_testa)
    : ime(ime_testa), funkcija(f), fajl(fajl_testa), sledeci(nullptr)
{
    // Dodaje na kraj, da se testovi izvršavaju redom kojim su napisani.
    if (g_prvi == nullptr) {
        g_prvi = this;
    } else {
        g_poslednji->sledeci = this;
    }
    g_poslednji = this;
}

void TestOkvir_Neuspeh(const char* fajl, int linija, const char* izraz)
{
    InterlockedIncrement(&g_neuspesi);
    printf("      %s:%d: nije ispunjeno: %s\n", fajl, linija, izraz);
    fflush(stdout);
}

void TestOkvir_NeuspehBrojevi(const char* fajl, int linija, const char* izraz,
                              long long ocekivano, long long dobijeno)
{
    InterlockedIncrement(&g_neuspesi);
    printf("      %s:%d: %s: ocekivano %lld, dobijeno %lld\n", fajl, linija, izraz, ocekivano, dobijeno);
    fflush(stdout);
}

int TestOkvir_PokreniSve(const char* prefiks)
{
    int ukupno = 0;
    int pali = 0;
    const size_t duzina_prefiksa = prefiks != nullptr ? strlen(prefiks) : 0;

    for (TestRegistracija* t = g_prvi; t != nullptr; t = t->sledeci) {
        if (prefiks != nullptr && strncmp(t->ime, prefiks, duzina_prefiksa) != 0) {
            continue;
        }
        ++ukupno;
        InterlockedExchange(&g_neuspesi, 0);

        const ULONGLONG pocetak = GetTickCount64();
        t->funkcija();
        const ULONGLONG trajanje = GetTickCount64() - pocetak;

        if (InterlockedCompareExchange(&g_neuspesi, 0, 0) == 0) {
            printf("[ OK ] %s (%llu ms)\n", t->ime, trajanje);
        } else {
            ++pali;
            printf("[PAO ] %s (%s)\n", t->ime, t->fajl);
        }
        fflush(stdout);
    }

    printf("\nTestova: %d, proslo: %d, palo: %d\n", ukupno, ukupno - pali, pali);
    return pali;
}
