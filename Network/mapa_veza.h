#pragma once
/**
 * @file mapa_veza.h
 * Mapa soket → podaci veze (K8). Zasebna instanca generičke mape HashMap (A1) koju koristi
 * samo T_send (PODELA_RADA, odeljak 3).
 *
 * Ključ je vrednost soketa, jedinstvena među otvorenim vezama. Ako Windows posle zatvaranja
 * dodeli isti handle novoj vezi, T_send ponovo koristi postojeći zapis (slanje.h).
 * Mapa čuva kopiju pokazivača. Podatke veze ne poseduje, ne čita ih i ne oslobađa.
 *
 * Nije bezbedna za istovremeni pristup iz više niti.
 */

#include "platforma.h"
#include "hashmap.h"

struct MapaVeza {
    HashMap mapa;
};

/// Priprema praznu mapu sa najmanje `pocetno_korpi` korpi (zaokruženo naviše na stepen dvojke,
/// najmanje 8). Vraća false ako alokacija ne uspe; tada je mapa prazna i
/// MapaVeza_Oslobodi je bezbedan.
bool MapaVeza_Inicijalizuj(MapaVeza* m, uint32_t pocetno_korpi);

/// Oslobađa sve čvorove i niz korpi (ne i vrednosti). Sme se pozvati više puta.
void MapaVeza_Oslobodi(MapaVeza* m);

/// Vrednost za ključ, ili nullptr ako ga nema.
void* MapaVeza_Nadji(const MapaVeza* m, SOCKET kljuc);

/// Dodaje par. Vraća false ako mapa nije inicijalizovana, ključ već postoji, vrednost je
/// nullptr ili alokacija čvora ne uspe. Tada se mapa ne menja. Ako ne uspe samo proširenje
/// niza korpi, par se ipak dodaje u postojeće korpe i vraća se true.
bool MapaVeza_Dodaj(MapaVeza* m, SOCKET kljuc, void* vrednost);

/// Uklanja ključ i vraća njegovu vrednost, ili nullptr ako ga nema.
void* MapaVeza_Ukloni(MapaVeza* m, SOCKET kljuc);

/// Broj elemenata.
uint32_t MapaVeza_Broj(const MapaVeza* m);
