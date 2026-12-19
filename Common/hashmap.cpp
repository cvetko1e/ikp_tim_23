#include "platforma.h"

#include "hashmap.h"

#include <stdlib.h>
#include <string.h>

static const uint32_t NAJMANJE_KORPI = 8;

// Vrednost počinje odmah iza čvora, pa veličina čvora mora da očuva poravnanje za svaki tip.
static_assert(sizeof(HashMapCvor) % 16 == 0, "vrednost iza cvora ne bi bila poravnata");

/// Vrednost elementa: prvi bajt iza čvora.
static void* Vrednost(HashMapCvor* cvor)
{
    return cvor + 1;
}

/// Korpa za ključ. Završni korak funkcije MurmurHash3 meša sve bitove, pa i uzastopni ID-jevi,
/// soketi (umnošci broja 4) i složeni ključevi daju ravnomerno popunjene korpe.
static uint32_t Korpa(uint64_t kljuc, uint32_t broj_korpi)
{
    uint64_t h = kljuc;
    h ^= h >> 33;
    h *= 0xff51afd7ed558ccdULL;
    h ^= h >> 33;
    h *= 0xc4ceb9fe1a85ec53ULL;
    h ^= h >> 33;
    return static_cast<uint32_t>(h & (broj_korpi - 1));
}

/// Niz praznih korpi, ili nullptr ako nema memorije.
static HashMapCvor** AlocirajKorpe(uint32_t broj_korpi)
{
    return static_cast<HashMapCvor**>(calloc(broj_korpi, sizeof(HashMapCvor*)));
}

/// Stavlja čvor na početak liste u njegovoj korpi. Ne menja broj elemenata.
static void UmetniNaPocetak(HashMapCvor** korpe, uint32_t broj_korpi, HashMapCvor* cvor)
{
    const uint32_t i = Korpa(cvor->kljuc, broj_korpi);
    cvor->sledeci = korpe[i];
    korpe[i] = cvor;
}

/// Udvostručuje broj korpi i prevezuje postojeće čvorove. Ako nema memorije, mapa ostaje
/// ispravna sa starim korpama, samo sa dužim listama.
static void Prosiri(HashMap* m)
{
    if (m->broj_korpi > UINT32_MAX / 2) {
        return;
    }
    const uint32_t novi_broj = m->broj_korpi * 2;
    HashMapCvor** nove = AlocirajKorpe(novi_broj);
    if (nove == nullptr) {
        return;
    }

    for (uint32_t i = 0; i < m->broj_korpi; ++i) {
        HashMapCvor* cvor = m->korpe[i];
        while (cvor != nullptr) {
            HashMapCvor* sledeci = cvor->sledeci;
            UmetniNaPocetak(nove, novi_broj, cvor);
            cvor = sledeci;
        }
    }
    free(m->korpe);
    m->korpe = nove;
    m->broj_korpi = novi_broj;
}

uint64_t HashMap_SloziKljuc(uint32_t visi, uint32_t nizi)
{
    return (static_cast<uint64_t>(visi) << 32) | nizi;
}

bool HashMap_Inicijalizuj(HashMap* m, uint32_t velicina_vrednosti, uint32_t pocetno_korpi)
{
    *m = {};
    if (velicina_vrednosti == 0) {
        return false;
    }

    uint32_t broj_korpi = NAJMANJE_KORPI;
    while (broj_korpi < pocetno_korpi) {
        if (broj_korpi > UINT32_MAX / 2) {
            return false;
        }
        broj_korpi *= 2;
    }

    m->korpe = AlocirajKorpe(broj_korpi);
    if (m->korpe == nullptr) {
        return false;
    }
    m->broj_korpi = broj_korpi;
    m->velicina_vrednosti = velicina_vrednosti;
    return true;
}

void HashMap_Oslobodi(HashMap* m)
{
    HashMap_Isprazni(m);
    free(m->korpe);
    *m = {};
}

void HashMap_Isprazni(HashMap* m)
{
    for (uint32_t i = 0; i < m->broj_korpi; ++i) {
        HashMapCvor* cvor = m->korpe[i];
        while (cvor != nullptr) {
            HashMapCvor* sledeci = cvor->sledeci;
            free(cvor);
            cvor = sledeci;
        }
        m->korpe[i] = nullptr;
    }
    m->broj = 0;
}

uint32_t HashMap_Broj(const HashMap* m)
{
    return m->broj;
}

void* HashMap_Nadji(const HashMap* m, uint64_t kljuc)
{
    if (m->korpe == nullptr) {
        return nullptr;
    }
    for (HashMapCvor* c = m->korpe[Korpa(kljuc, m->broj_korpi)]; c != nullptr; c = c->sledeci) {
        if (c->kljuc == kljuc) {
            return Vrednost(c);
        }
    }
    return nullptr;
}

void* HashMap_Dodaj(HashMap* m, uint64_t kljuc, const void* vrednost)
{
    if (m->korpe == nullptr || m->broj == UINT32_MAX || HashMap_Nadji(m, kljuc) != nullptr) {
        return nullptr;
    }

    const size_t velicina = sizeof(HashMapCvor) + m->velicina_vrednosti;
    HashMapCvor* cvor = static_cast<HashMapCvor*>(malloc(velicina));
    if (cvor == nullptr) {
        return nullptr;
    }
    cvor->kljuc = kljuc;
    if (vrednost != nullptr) {
        memcpy(Vrednost(cvor), vrednost, m->velicina_vrednosti);
    } else {
        memset(Vrednost(cvor), 0, m->velicina_vrednosti);
    }

    UmetniNaPocetak(m->korpe, m->broj_korpi, cvor);
    ++m->broj;
    if (m->broj * 4ULL > m->broj_korpi * 3ULL) {
        Prosiri(m);
    }
    return Vrednost(cvor);
}

bool HashMap_Ukloni(HashMap* m, uint64_t kljuc, void* uklonjena)
{
    if (m->korpe == nullptr) {
        return false;
    }

    // `veza` pokazuje na pokazivač koji vodi do čvora, pa prvi čvor u korpi nije poseban slučaj.
    HashMapCvor** veza = &m->korpe[Korpa(kljuc, m->broj_korpi)];
    while (*veza != nullptr) {
        HashMapCvor* cvor = *veza;
        if (cvor->kljuc == kljuc) {
            if (uklonjena != nullptr) {
                memcpy(uklonjena, Vrednost(cvor), m->velicina_vrednosti);
            }
            *veza = cvor->sledeci;
            free(cvor);
            --m->broj;
            return true;
        }
        veza = &cvor->sledeci;
    }
    return false;
}

void HashMap_Obidji(HashMap* m, HashMapPosetilac posetilac, void* kontekst)
{
    for (uint32_t i = 0; i < m->broj_korpi; ++i) {
        HashMapCvor** veza = &m->korpe[i];
        while (*veza != nullptr) {
            HashMapCvor* cvor = *veza;
            if (posetilac(cvor->kljuc, Vrednost(cvor), kontekst) == HashMapAkcija::UKLONI) {
                *veza = cvor->sledeci;
                free(cvor);
                --m->broj;
            } else {
                veza = &cvor->sledeci;
            }
        }
    }
}
