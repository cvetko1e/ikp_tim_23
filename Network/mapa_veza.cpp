/**
 * @file mapa_veza.cpp
 * Mapa soket → podaci veze za T_send (K8). Opis je u mapa_veza.h.
 */

#include "mapa_veza.h"

bool MapaVeza_Inicijalizuj(MapaVeza* m, uint32_t pocetno_korpi)
{
    return HashMap_Inicijalizuj(&m->mapa, static_cast<uint32_t>(sizeof(void*)), pocetno_korpi);
}

void MapaVeza_Oslobodi(MapaVeza* m)
{
    HashMap_Oslobodi(&m->mapa);
}

void* MapaVeza_Nadji(const MapaVeza* m, SOCKET kljuc)
{
    // HashMap vraća adresu sačuvane kopije pokazivača.
    void* const* vrednost =
        static_cast<void* const*>(HashMap_Nadji(&m->mapa, static_cast<uint64_t>(kljuc)));
    return vrednost != nullptr ? *vrednost : nullptr;
}

bool MapaVeza_Dodaj(MapaVeza* m, SOCKET kljuc, void* vrednost)
{
    return vrednost != nullptr &&
           HashMap_Dodaj(&m->mapa, static_cast<uint64_t>(kljuc), &vrednost) != nullptr;
}

void* MapaVeza_Ukloni(MapaVeza* m, SOCKET kljuc)
{
    void* vrednost = nullptr;
    HashMap_Ukloni(&m->mapa, static_cast<uint64_t>(kljuc), &vrednost);
    return vrednost;
}

uint32_t MapaVeza_Broj(const MapaVeza* m)
{
    return HashMap_Broj(&m->mapa);
}
