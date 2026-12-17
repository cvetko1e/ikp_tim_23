/**
 * @file mapa_veza.cpp
 * Privremena hash mapa soket → podaci veze za T_send (K8), dok ne stigne HashMap iz A1.
 * Opis je u mapa_veza.h.
 */

#include "mapa_veza.h"

#include <stdlib.h>

namespace {

/// Završni korak MurmurHash3 meša i više bitove soketa pre izbora korpe.
uint32_t Indeks(SOCKET kljuc, uint32_t broj_korpi)
{
    uint64_t h = static_cast<uint64_t>(kljuc);
    h ^= h >> 33;
    h *= 0xff51afd7ed558ccdULL;
    h ^= h >> 33;
    h *= 0xc4ceb9fe1a85ec53ULL;
    h ^= h >> 33;
    return static_cast<uint32_t>(h & (broj_korpi - 1));
}

/// Umeće već alociran čvor na početak odgovarajuće liste.
void Povezi(MapaVeza* m, MapaVezaCvor* cvor)
{
    const uint32_t i = Indeks(cvor->kljuc, m->broj_korpi);
    cvor->sledeci = m->korpe[i];
    m->korpe[i] = cvor;
    ++m->broj;
}

/// Premešta čvorove tek kada je novi niz korpi spreman.
void Prosiri(MapaVeza* m)
{
    MapaVeza nova;
    if (m->broj_korpi > UINT32_MAX / 2 ||
        !MapaVeza_Inicijalizuj(&nova, m->broj_korpi * 2)) {
        return;
    }

    for (uint32_t i = 0; i < m->broj_korpi; ++i) {
        MapaVezaCvor* cvor = m->korpe[i];
        while (cvor != nullptr) {
            MapaVezaCvor* sledeci = cvor->sledeci;
            Povezi(&nova, cvor);
            cvor = sledeci;
        }
    }
    free(m->korpe);
    *m = nova;
}

}  // namespace

bool MapaVeza_Inicijalizuj(MapaVeza* m, uint32_t pocetno_korpi)
{
    *m = {};
    uint32_t broj = 8;
    while (broj < pocetno_korpi) {
        if (broj > UINT32_MAX / 2) {
            return false;
        }
        broj *= 2;
    }
    m->korpe = static_cast<MapaVezaCvor**>(calloc(broj, sizeof(MapaVezaCvor*)));
    if (m->korpe == nullptr) {
        return false;
    }
    m->broj_korpi = broj;
    return true;
}

void MapaVeza_Oslobodi(MapaVeza* m)
{
    for (uint32_t i = 0; i < m->broj_korpi; ++i) {
        MapaVezaCvor* cvor = m->korpe[i];
        while (cvor != nullptr) {
            MapaVezaCvor* sledeci = cvor->sledeci;
            free(cvor);
            cvor = sledeci;
        }
    }
    free(m->korpe);
    *m = {};
}

void* MapaVeza_Nadji(const MapaVeza* m, SOCKET kljuc)
{
    if (m->korpe == nullptr) {
        return nullptr;
    }
    const uint32_t i = Indeks(kljuc, m->broj_korpi);
    for (MapaVezaCvor* c = m->korpe[i]; c != nullptr; c = c->sledeci) {
        if (c->kljuc == kljuc) {
            return c->vrednost;
        }
    }
    return nullptr;
}

bool MapaVeza_Dodaj(MapaVeza* m, SOCKET kljuc, void* vrednost)
{
    if (vrednost == nullptr || m->broj == UINT32_MAX || MapaVeza_Nadji(m, kljuc) != nullptr) {
        return false;
    }
    MapaVezaCvor* cvor = static_cast<MapaVezaCvor*>(malloc(sizeof(MapaVezaCvor)));
    if (cvor == nullptr) {
        return false;
    }
    if (m->korpe == nullptr && !MapaVeza_Inicijalizuj(m, 8)) {
        free(cvor);
        return false;
    }

    *cvor = {kljuc, vrednost, nullptr};
    Povezi(m, cvor);
    if (m->broj * 4ULL > m->broj_korpi * 3ULL) {
        Prosiri(m);
    }
    return true;
}

void* MapaVeza_Ukloni(MapaVeza* m, SOCKET kljuc)
{
    if (m->korpe == nullptr) {
        return nullptr;
    }
    MapaVezaCvor** veza = &m->korpe[Indeks(kljuc, m->broj_korpi)];
    while (*veza != nullptr) {
        MapaVezaCvor* cvor = *veza;
        if (cvor->kljuc == kljuc) {
            void* vrednost = cvor->vrednost;
            *veza = cvor->sledeci;
            free(cvor);
            --m->broj;
            return vrednost;
        }
        veza = &cvor->sledeci;
    }
    return nullptr;
}

uint32_t MapaVeza_Broj(const MapaVeza* m)
{
    return m->broj;
}
