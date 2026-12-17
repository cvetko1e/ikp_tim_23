/**
 * @file test_bajt_bafer.cpp
 * Testovi proširivog bafera (K8): dodavanje, pomeranje bez proširenja, rast preko 64 KB uz
 * delimično slanje, oslobađanje velikog niza i zaštita od prekoračenja dužine.
 */

#include "bajt_bafer.h"
#include "test_okvir.h"

#include <string.h>

namespace {

struct TestBafer {
    BajtBafer b;

    /// Priprema prazan bafer za test.
    TestBafer() { BajtBafer_Inicijalizuj(&b); }

    /// Oslobađa niz i kada provera prekine test.
    ~TestBafer() { BajtBafer_Oslobodi(&b); }
};

/// Daje očekivani bajt na apsolutnoj poziciji u toku.
uint8_t Bajt(uint32_t i)
{
    return static_cast<uint8_t>((i * 37 + i / 256) & 255);
}

/// Poredi početak bafera sa zadatim delom toka.
bool Odgovara(const BajtBafer* b, uint32_t prvi, uint32_t n)
{
    const uint8_t* p = BajtBafer_Podaci(b);
    if (p == nullptr || BajtBafer_Duzina(b) < n) {
        return false;
    }
    for (uint32_t i = 0; i < n; ++i) {
        if (p[i] != Bajt(prvi + i)) {
            return false;
        }
    }
    return true;
}

}  // namespace

/// Dodavanje nula bajtova ne alocira niz i ne menja postojeće podatke.
TEST(BajtBafer_PrazanIDodavanje)
{
    TestBafer t;
    BajtBafer* b = &t.b;
    PROVERI_JEDNAKO(0, BajtBafer_Duzina(b));
    PROVERI(BajtBafer_Podaci(b) == nullptr);
    PROVERI(b->podaci == nullptr);
    PROVERI(BajtBafer_Dodaj(b, nullptr, 0));
    PROVERI(b->podaci == nullptr);
    PROVERI_JEDNAKO(0, b->kapacitet);

    const uint8_t niz[] = {0, 255, 1, 128, 0};
    PROVERI(BajtBafer_Dodaj(b, niz, 2));
    PROVERI(BajtBafer_Dodaj(b, niz + 2, 3));
    PROVERI(BajtBafer_Dodaj(b, nullptr, 0));
    PROVERI_JEDNAKO(sizeof(niz), BajtBafer_Duzina(b));
    PROVERI(memcmp(niz, BajtBafer_Podaci(b), sizeof(niz)) == 0);
    BajtBafer_Oslobodi(b);
    BajtBafer_Oslobodi(b);
    PROVERI(b->podaci == nullptr);
    PROVERI_JEDNAKO(0, b->kapacitet);
    PROVERI_JEDNAKO(0, b->duzina);
}

/// Pomeranje je potrebno tek kad se popuni kraj niza.
TEST(BajtBafer_PomeranjeBezProsirenja)
{
    TestBafer t;
    BajtBafer* b = &t.b;
    uint8_t niz[80];
    for (uint32_t i = 0; i < 80; ++i) {
        niz[i] = Bajt(i);
    }
    PROVERI(BajtBafer_Dodaj(b, niz, 50));
    uint8_t* stari = b->podaci;
    PROVERI_JEDNAKO(64, b->kapacitet);
    BajtBafer_Ukloni(b, 16);
    PROVERI(BajtBafer_Dodaj(b, niz + 50, 14));
    PROVERI_JEDNAKO(16, b->pocetak);
    PROVERI(Odgovara(b, 16, 48));
    PROVERI(BajtBafer_Dodaj(b, niz + 64, 16));
    PROVERI(stari == b->podaci);
    PROVERI_JEDNAKO(64, b->kapacitet);
    PROVERI_JEDNAKO(0, b->pocetak);
    PROVERI_JEDNAKO(64, BajtBafer_Duzina(b));
    PROVERI(Odgovara(b, 16, 64));
}

/// Proverava svaki poslati deo i ceo zaostatak po prelasku 64 KiB.
TEST(BajtBafer_RastUzDelimicnoSlanje)
{
    TestBafer t;
    BajtBafer* b = &t.b;
    uint32_t dodato = 0;
    uint32_t poslato = 0;
    for (uint32_t i = 0; i < 2400; ++i) {
        uint8_t poruka[36];
        for (uint32_t j = 0; j < 36; ++j) {
            poruka[j] = Bajt(dodato + j);
        }
        PROVERI(BajtBafer_Dodaj(b, poruka, 36));
        dodato += 36;
        const uint32_t n = 1 + i % 15;
        PROVERI(Odgovara(b, poslato, n));
        BajtBafer_Ukloni(b, n);
        poslato += n;
        PROVERI_JEDNAKO(dodato - poslato, BajtBafer_Duzina(b));
    }
    PROVERI(dodato - poslato > 65536);
    PROVERI(Odgovara(b, poslato, dodato - poslato));
    BajtBafer_Ukloni(b, dodato - poslato);
    PROVERI(b->podaci == nullptr);
    PROVERI_JEDNAKO(0, b->kapacitet);
    PROVERI_JEDNAKO(0, b->pocetak);
    PROVERI_JEDNAKO(0, BajtBafer_Duzina(b));
}

/// Oba načina pražnjenja zadržavaju niz tačno na granici.
TEST(BajtBafer_GranicaZadrzavanja)
{
    TestBafer t;
    BajtBafer* b = &t.b;
    const uint8_t niz[BAJT_BAFER_ZADRZI_B + 1] = {};
    PROVERI(BajtBafer_Dodaj(b, niz, BAJT_BAFER_ZADRZI_B));
    uint8_t* stari = b->podaci;
    BajtBafer_Ukloni(b, 3);
    BajtBafer_Ukloni(b, UINT32_MAX);
    PROVERI(b->podaci == stari);
    PROVERI_JEDNAKO(BAJT_BAFER_ZADRZI_B, b->kapacitet);
    PROVERI_JEDNAKO(0, b->pocetak);
    PROVERI(BajtBafer_Podaci(b) == nullptr);
    PROVERI(BajtBafer_Dodaj(b, niz, 7));
    BajtBafer_Isprazni(b);
    PROVERI(b->podaci == stari);
    PROVERI_JEDNAKO(0, BajtBafer_Duzina(b));
    PROVERI(BajtBafer_Dodaj(b, niz, BAJT_BAFER_ZADRZI_B + 1));
    PROVERI(b->kapacitet > BAJT_BAFER_ZADRZI_B);
    BajtBafer_Isprazni(b);
    PROVERI(b->podaci == nullptr);
    PROVERI_JEDNAKO(0, b->kapacitet);
    PROVERI_JEDNAKO(0, BajtBafer_Duzina(b));
}

/// Zbir koji ne staje u uint32_t mora biti odbijen pre čitanja izvora.
TEST(BajtBafer_PrevelikaDuzina)
{
    TestBafer t;
    BajtBafer* b = &t.b;
    const uint8_t niz[] = {3, 4, 5};
    PROVERI(BajtBafer_Dodaj(b, niz, 3));
    BajtBafer_Ukloni(b, 1);
    const BajtBafer pre = *b;
    PROVERI(!BajtBafer_Dodaj(b, niz, UINT32_MAX));
    PROVERI(pre.podaci == b->podaci);
    PROVERI_JEDNAKO(pre.kapacitet, b->kapacitet);
    PROVERI_JEDNAKO(pre.pocetak, b->pocetak);
    PROVERI_JEDNAKO(pre.duzina, b->duzina);
    PROVERI(memcmp(niz + 1, BajtBafer_Podaci(b), 2) == 0);
}
