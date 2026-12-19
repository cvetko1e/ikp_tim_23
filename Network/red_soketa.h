#pragma once
/**
 * @file red_soketa.h
 * Zaštićen red novih veza (K7). T_accept i T_roditelj kroz njega predaju nove sokete jednoj
 * T_io niti, a ona ih preuzima kada je probudi soket za buđenje.
 *
 * Fiksni kapacitet, FIFO, jedna CRITICAL_SECTION. Red ne blokira: pun ili zatvoren red
 * odbija upis, a prazan red odmah vraća false. Buđenje primaoca nije deo reda; pošiljalac
 * posle uspešnog upisa poziva Budjenje_Posalji.
 * Red ne zatvara sokete. Ko zatvori ili oslobodi red, prethodno izvadi preostale veze i
 * zatvori ih (PODELA_RADA 5.5, korak 4: za sokete u redu novih veza odgovara glavna nit).
 */

#include "tipovi.h"

/// Veza koja čeka da je T_io preuzme.
struct NovaVeza {
    IdVeze id;
    bool   roditelj;  ///< veza ka roditelju: T_io šalje PARENT_UP i PARENT_DOWN umesto DISCONNECT
};

struct RedSoketa {
    NovaVeza*        niz;
    uint32_t         kapacitet;
    uint32_t         glava;     ///< indeks najstarije veze
    uint32_t         broj;      ///< koliko veza čeka
    bool             zatvoren;
    CRITICAL_SECTION cs;
};

/// Alocira niz za `kapacitet` veza (> 0) i inicijalizuje zaključavanje.
/// Pri neuspehu vraća false i red ostaje u stanju koje RedSoketa_Oslobodi bezbedno prima.
bool RedSoketa_Inicijalizuj(RedSoketa* r, uint32_t kapacitet);

/// Oslobađa niz i zaključavanje. Ne zatvara sokete koji su ostali u redu.
/// Bezbedno i dvaput i posle neuspele inicijalizacije.
void RedSoketa_Oslobodi(RedSoketa* r);

/// Dodaje vezu na kraj reda. Vraća false ako je red pun ili zatvoren.
bool RedSoketa_Stavi(RedSoketa* r, const NovaVeza* v);

/// Vadi najstariju vezu. Vraća false ako je red prazan. Radi i posle RedSoketa_Zatvori.
bool RedSoketa_Uzmi(RedSoketa* r, NovaVeza* v);

/// Zatvara red za upis. Veze koje su već u redu mogu se izvaditi sa RedSoketa_Uzmi.
void RedSoketa_Zatvori(RedSoketa* r);

/// Broj veza u redu.
uint32_t RedSoketa_Broj(RedSoketa* r);
