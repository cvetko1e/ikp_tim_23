#pragma once
/**
 * @file stablo.h
 * Stablo agregatora za ispis u Izvoru (A3). T_prijem u njega upisuje STATUS poruke, a T_ispis iz
 * njega pravi tekst (DIZAJN.md: Kratak opis, Strukture podataka).
 *
 * Čvorovi su povezani kao prvo dete i sledeći brat, pa čvor može imati proizvoljan broj dece bez
 * dodatnog niza. Deca istog roditelja su sortirana po id-ju, da redosled u ispisu ne zavisi od
 * toga čiji je STATUS pre stigao. Čvor se po id-ju nalazi preko HashMap iz A1. Koren strukture je
 * Izvor (id 0), a ispod njega je centralni agregator.
 *
 * STATUS deteta može da stigne pre STATUS-a roditelja. Tada se za roditelja pravi čvor bez
 * podataka, privremeno ispod Izvora, a na svoje mesto prelazi sa svojim prvim STATUS-om.
 *
 * Kada čvorovi zamene mesta, njihovi STATUS-i neko vreme mogu da čine krug. Tada je jedan od njih
 * privremeno ispod Izvora, a na mesto iz svog poslednjeg STATUS-a se vraća čim kruga više nema, ma
 * čiji STATUS ga je uklonio.
 *
 * Čvorovi se ne uklanjaju: agregator koji prestane da šalje STATUS ostaje u ispisu sa oznakom
 * NEDOSTUPAN i poslednjim poznatim vrednostima.
 *
 * Nije bezbedno za istovremeni pristup iz više niti: Izvor ga štiti sa CRITICAL_SECTION.
 */

#include "hashmap.h"
#include "tipovi.h"

struct StabloCvor {
    uint32_t    id;
    bool        ima_status;         ///< false dok ne stigne prvi STATUS ovog čvora
    uint64_t    vreme_statusa_ms;   ///< GetTickCount64() kada je stigao poslednji STATUS
    TeloStatus  status;             ///< poslednje poznate vrednosti
    StabloCvor* roditelj;           ///< nullptr samo za Izvor
    StabloCvor* prvo_dete;
    StabloCvor* sledeci_brat;
};

struct Stablo {
    HashMap     cvorovi;  ///< id → StabloCvor; mapa je vlasnik svih čvorova
    StabloCvor* izvor;    ///< čvor sa id 0
};

/// Priprema stablo u kome je samo Izvor. Vraća false ako nema memorije; tada je struktura u
/// praznom stanju.
bool Stablo_Inicijalizuj(Stablo* s);

/// Oslobađa sve čvorove i vraća strukturu u prazno stanje. Sme se pozvati više puta.
void Stablo_Oslobodi(Stablo* s);

/// Upisuje STATUS: dodaje čvor ili osvežava postojeći i, ako je parent_id drugačiji, premešta ga
/// sa celim podstablom ispod novog roditelja. `sada_ms` je GetTickCount64(). Vraća false ako je
/// id jednak 0 ili parent_id, ako stablo nije inicijalizovano ili nema memorije; čvorovi koji već
/// imaju podatke se tada ne menjaju.
bool Stablo_Azuriraj(Stablo* s, const TeloStatus* status, uint64_t sada_ms);

/// Čvor sa datim id-jem, ili nullptr ako ga nema. Važi do Stablo_Oslobodi.
const StabloCvor* Stablo_Nadji(const Stablo* s, uint32_t id);

/// Broj agregatora u stablu, zajedno sa onima čiji STATUS još nije stigao. Izvor se ne računa.
uint32_t Stablo_Broj(const Stablo* s);

/// Da li je poslednji STATUS stigao pre najviše Konst::STATUS_ZASTAREO_MS.
bool StabloCvor_Dostupan(const StabloCvor* cvor, uint64_t sada_ms);

/// Upisuje prikaz stabla u `tekst`: jedan red po agregatoru, uvučen po dubini, sa snagom u kW.
/// Upisuje najviše `kapacitet` - 1 znakova i završnu nulu. Vraća dužinu celog prikaza bez završne
/// nule, pa je prikaz skraćen ako je rezultat >= kapacitet. `tekst` sme biti nullptr ako je
/// kapacitet 0. T_ispis poziva ovo pod zaključavanjem, a na konzolu piše posle otključavanja.
size_t Stablo_Prikaz(const Stablo* s, uint64_t sada_ms, char* tekst, size_t kapacitet);
