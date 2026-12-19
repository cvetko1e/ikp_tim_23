#pragma once
/**
 * @file red.h
 * Proširivi blokirajući red poruka (K4). Ulazni red: T_io, T_tajmer i T_roditelj stavljaju,
 * T_obrada uzima. Izlazni red: T_obrada stavlja, T_send uzima.
 * Izvor: DIZAJN.md (Niti i sinhronizacija), PODELA_RADA (odeljci 3 i 5.5).
 *
 * Pravila:
 * - Red čuva kopije poruka i vraća ih po redosledu upisa (FIFO).
 * - Zaštićen je jednom CRITICAL_SECTION i dvema CONDITION_VARIABLE (nije_prazan, nije_pun).
 * - Niz raste (npr. udvostručavanjem) do max_kapacitet poruka. Kada je u redu max_kapacitet
 *   poruka, Red_Stavi čeka da se oslobodi mesto ili da se red zatvori.
 * - Red_Zatvori: budi sve koji čekaju; novi upisi vraćaju false; poruke koje su već u redu
 *   i dalje se preuzimaju do kraja; tek zatvoren i prazan red vraća IshodReda::Zatvoreno.
 * - Red_ZavrsiUlaz: pod istim zaključavanjem dodaje SHUTDOWN kao poslednju poruku i zatvara red.
 *   Za SHUTDOWN postoji rezervisano mesto, pa uspeva i kada je red pun i ne zavisi od nove
 *   alokacije (niz uvek ima bar jedno slobodno mesto više od broja poruka).
 */

#include "platforma.h"
#include "tipovi.h"

/// Ishod Red_Uzmi.
enum class IshodReda {
    Preuzeto,   ///< poruka je kopirana u *p
    Isteklo,    ///< isteklo je vreme čekanja, a red je otvoren i prazan
    Zatvoreno   ///< red je zatvoren i prazan
};

struct Red {
    Poruka*            niz;            ///< kružni niz poruka dužine kapacitet
    uint32_t           kapacitet;      ///< trenutna dužina niza
    uint32_t           max_kapacitet;  ///< najviše poruka u redu (bez rezervisanog mesta za SHUTDOWN)
    uint32_t           glava;          ///< indeks najstarije poruke
    uint32_t           broj;           ///< broj poruka u redu
    bool               zatvoren;
    CRITICAL_SECTION   cs;
    CONDITION_VARIABLE nije_prazan;
    CONDITION_VARIABLE nije_pun;
};

/// Priprema red sa početnim kapacitetom (> 0) i najvećim brojem poruka
/// (max_kapacitet >= pocetni_kapacitet). Vraća false ako su parametri neispravni ili
/// alokacija ne uspe; tada red nije inicijalizovan i ne sme se koristiti.
bool Red_Inicijalizuj(Red* red, uint32_t pocetni_kapacitet, uint32_t max_kapacitet);

/// Oslobađa niz i sinhronizacione objekte. Poziva se tek kada nijedna nit više ne koristi red.
/// Ponovljeni poziv nad već oslobođenim redom nema efekta.
void Red_Oslobodi(Red* red);

/// Stavlja kopiju poruke na kraj reda. Ako je red pun, čeka dok se ne oslobodi mesto ili dok
/// se red ne zatvori. Vraća false ako je red zatvoren (pre ili tokom čekanja) ili ako
/// proširenje niza ne uspe; tada poruka nije upisana.
bool Red_Stavi(Red* red, const Poruka* p);

/// Uzima najstariju poruku. Čeka najviše timeout_ms milisekundi
/// (0 = bez čekanja, INFINITE = bez ograničenja).
IshodReda Red_Uzmi(Red* red, Poruka* p, DWORD timeout_ms);

/// Zatvara red za upis i budi sve niti koje čekaju u Red_Stavi i Red_Uzmi.
void Red_Zatvori(Red* red);

/// U jednom zaključavanju dodaje poruku tipa SHUTDOWN kao poslednju i zatvara red
/// (PODELA_RADA 5.5, korak 2). Budi sve koji čekaju. Vraća false ako je red već bio zatvoren;
/// tada se SHUTDOWN ne dodaje.
bool Red_ZavrsiUlaz(Red* red);

/// Trenutni broj poruka u redu (za testove i dijagnostiku).
uint32_t Red_Broj(Red* red);

/// Da li je red zatvoren za upis (Red_Zatvori ili Red_ZavrsiUlaz). Proizvođač tako razlikuje
/// zatvoren red od neuspelog proširenja niza kada Red_Stavi vrati false.
bool Red_JeZatvoren(Red* red);
