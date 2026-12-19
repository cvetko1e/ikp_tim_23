#pragma once
/**
 * @file hashmap.h
 * Generička hash mapa (A1). Koriste je T_obrada za HM1, HM2 i HM3 i Izvor za mapu
 * id → čvor (DIZAJN.md: Strukture podataka), svako svoju instancu.
 *
 * Sudari se rešavaju ulančavanjem: niz korpi, u svakoj jednostruko spregnuta lista čvorova.
 * Kada broj elemenata pređe 0,75 · broj korpi, broj korpi se udvostručuje (rehash).
 *
 * Ključ je uint64_t. Ključ iz dva dela, npr. (klijent, req_id) za HM2, pravi HashMap_SloziKljuc.
 * Vrednost je bilo koja struktura čija je veličina zadata pri inicijalizaciji. Mapa čuva njenu
 * kopiju, pa pozivalac ne alocira i ne oslobađa zapise. Ako vrednost sadrži pokazivač, mapa ne
 * oslobađa ono na šta on pokazuje.
 *
 * Pokazivač na vrednost (iz HashMap_Dodaj ili HashMap_Nadji) važi dok se taj ključ ne ukloni.
 * Dodavanje i uklanjanje drugih ključeva i proširenje ga ne menjaju, jer se čvorovi ne premeštaju
 * u memoriji.
 *
 * Nije bezbedna za istovremeni pristup iz više niti: zaključava pozivalac, ako je potrebno.
 */

#include <stdint.h>

/// Čvor liste u jednoj korpi. Vrednost je u istom bloku memorije, odmah iza čvora.
struct HashMapCvor {
    HashMapCvor* sledeci;
    uint64_t     kljuc;
};

struct HashMap {
    HashMapCvor** korpe;               ///< niz dužine broj_korpi
    uint32_t      broj_korpi;          ///< stepen dvojke
    uint32_t      broj;                ///< broj elemenata
    uint32_t      velicina_vrednosti;  ///< u bajtovima
};

/// Šta HashMap_Obidji radi sa elementom posle poziva funkcije.
enum class HashMapAkcija : uint8_t {
    ZADRZI,
    UKLONI
};

/// Poziva se za svaki element pri obilasku. Sme da menja vrednost, ali ne sme da dodaje,
/// uklanja ni prazni istu mapu: za uklanjanje tekućeg elementa vraća UKLONI.
typedef HashMapAkcija (*HashMapPosetilac)(uint64_t kljuc, void* vrednost, void* kontekst);

/// Spaja dva 32-bitna dela u jedan ključ. Različiti parovi uvek daju različite ključeve.
/// Za HM2 prvi deo je IdVeze.broj, a ne soket: soket ima 64 bita, a Windows ga ponovo koristi.
uint64_t HashMap_SloziKljuc(uint32_t visi, uint32_t nizi);

/// Priprema praznu mapu za vrednosti od `velicina_vrednosti` bajtova (> 0) sa najmanje
/// `pocetno_korpi` korpi (zaokruženo naviše na stepen dvojke, najmanje 8). Vraća false ako je
/// parametar neispravan ili alokacija ne uspe; tada je struktura u praznom stanju.
bool HashMap_Inicijalizuj(HashMap* m, uint32_t velicina_vrednosti, uint32_t pocetno_korpi);

/// Oslobađa sve elemente i niz korpi i vraća strukturu u prazno stanje (sva polja 0).
/// Sme se pozvati više puta. Pre ponovne upotrebe mapu treba inicijalizovati.
void HashMap_Oslobodi(HashMap* m);

/// Uklanja sve elemente, a niz korpi zadržava za dalju upotrebu.
void HashMap_Isprazni(HashMap* m);

/// Broj elemenata.
uint32_t HashMap_Broj(const HashMap* m);

/// Pokazivač na vrednost u mapi, ili nullptr ako ključa nema. Vrednost sme da se menja.
void* HashMap_Nadji(const HashMap* m, uint64_t kljuc);

/// Dodaje ključ sa kopijom vrednosti (nullptr = vrednost popunjena nulama). Vraća pokazivač na
/// vrednost u mapi. Vraća nullptr ako ključ već postoji, ako mapa nije inicijalizovana ili
/// ako alokacija čvora ne uspe; tada se mapa ne menja. Ako ne uspe samo proširenje niza
/// korpi, element se ipak dodaje u postojeće korpe.
void* HashMap_Dodaj(HashMap* m, uint64_t kljuc, const void* vrednost);

/// Uklanja ključ. Ako `uklonjena` nije nullptr, prvo u nju kopira vrednost. Vraća false ako
/// ključa nema; tada se `uklonjena` ne menja.
bool HashMap_Ukloni(HashMap* m, uint64_t kljuc, void* uklonjena);

/// Poziva `posetilac` tačno jednom za svaki element, neodređenim redosledom, i uklanja one za
/// koje on vrati UKLONI (npr. sva odobrenja klijenta kome je pukla veza).
void HashMap_Obidji(HashMap* m, HashMapPosetilac posetilac, void* kontekst);
