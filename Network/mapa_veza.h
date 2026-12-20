#pragma once
/**
 * @file mapa_veza.h
 * Mapa soket → podaci veze za T_send (K8). Hash mapa sa ulančavanjem: niz korpi, u svakoj
 * jednostruko spregnuta lista čvorova. Kada broj elemenata pređe 0,75 · broj korpi, broj korpi
 * se udvostručuje (rehash).
 *
 * PRIVREMENO: PODELA_RADA (odeljak 3) predviđa da K8 koristi zasebnu instancu Aleksine
 * generičke HashMap (A1). Dok A1 nije u repozitorijumu, T_send koristi ovu mapu. Interfejs je
 * namerno uzak, da bi se kasnije implementacija zamenila mapom iz A1 bez izmena u T_send.
 *
 * Ključ je vrednost soketa. Windows ne dodeljuje isti handle novoj vezi dok se stari ne zatvori,
 * a T_send zatvara soket tek posle uklanjanja iz mape, pa je ključ jedinstven dok je u mapi.
 * Mapa ne poseduje vrednosti: ne oslobađa ih i ne čita ih.
 *
 * Nije bezbedna za istovremeni pristup iz više niti: koristi je samo T_send.
 */

#include "platforma.h"

struct MapaVezaCvor {
    SOCKET        kljuc;
    void*         vrednost;
    MapaVezaCvor* sledeci;
};

struct MapaVeza {
    MapaVezaCvor** korpe;      ///< niz dužine broj_korpi (stepen dvojke) ili nullptr
    uint32_t       broj_korpi;
    uint32_t       broj;       ///< broj elemenata
};

/// Priprema praznu mapu sa najmanje `pocetno_korpi` korpi (zaokruženo naviše na stepen dvojke,
/// najmanje 8). Vraća false ako alokacija ne uspe; tada je mapa prazna i
/// MapaVeza_Oslobodi je bezbedan.
bool MapaVeza_Inicijalizuj(MapaVeza* m, uint32_t pocetno_korpi);

/// Oslobađa sve čvorove i niz korpi (ne i vrednosti). Sme se pozvati više puta.
void MapaVeza_Oslobodi(MapaVeza* m);

/// Vrednost za ključ, ili nullptr ako ga nema.
void* MapaVeza_Nadji(const MapaVeza* m, SOCKET kljuc);

/// Dodaje par. Vraća false ako ključ već postoji, ako je vrednost nullptr ili ako alokacija
/// čvora ne uspe; tada se mapa ne menja. Ako ne uspe samo proširenje niza korpi, par se ipak
/// dodaje u postojeće korpe i vraća se true.
bool MapaVeza_Dodaj(MapaVeza* m, SOCKET kljuc, void* vrednost);

/// Uklanja ključ i vraća njegovu vrednost, ili nullptr ako ga nema.
void* MapaVeza_Ukloni(MapaVeza* m, SOCKET kljuc);

/// Broj elemenata.
uint32_t MapaVeza_Broj(const MapaVeza* m);
