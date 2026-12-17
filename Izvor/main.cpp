/**
 * @file main.cpp
 * Izvor (Data destination): tačka ulaza. U M0 samo učitava i proverava konfiguraciju;
 * T_prijem i T_ispis dolaze u M2 (A6).
 */

#include "konfig.h"

#include <stdio.h>

int main(int argc, char** argv)
{
    KonfigIzvora k;
    char greska[256];
    if (!Konfig_Izvor(argc, argv, &k, greska, sizeof(greska))) {
        fprintf(stderr, "Greska: %s\n\n%s", greska, Konfig_Uputstvo("Izvor"));
        return 2;
    }
    printf("Izvor: port %u, ukupno %u.%03u kW, kasnjenje odgovora %u ms\n",
           static_cast<unsigned>(k.port), k.ukupno / 1000, k.ukupno % 1000, k.kasnjenje_ms);
    printf("M0: konfiguracija je ucitana; T_prijem i T_ispis dolaze u M2.\n");
    return 0;
}
