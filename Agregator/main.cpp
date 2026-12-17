/**
 * @file main.cpp
 * Agregator: tačka ulaza. U M0 samo učitava i proverava konfiguraciju; niti za mrežu i
 * obradu dolaze u M1 (K7–K9, A4–A5).
 */

#include "konfig.h"

#include <stdio.h>

int main(int argc, char** argv)
{
    KonfigAgregatora k;
    char greska[256];
    if (!Konfig_Agregator(argc, argv, &k, greska, sizeof(greska))) {
        fprintf(stderr, "Greska: %s\n\n%s", greska, Konfig_Uputstvo("Agregator"));
        return 2;
    }
    printf("Agregator %u: port %u, budzet %u.%03u kW, roditelj %s:%u, prag viska %u%%\n",
           k.id, static_cast<unsigned>(k.port), k.budzet / 1000, k.budzet % 1000,
           k.roditelj.ip, static_cast<unsigned>(k.roditelj.port), k.prag_viska_procenat);
    printf("M0: konfiguracija je ucitana; mrezni deo i obrada dolaze u M1.\n");
    return 0;
}
