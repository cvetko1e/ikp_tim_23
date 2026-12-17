/**
 * @file main.cpp
 * Potrošač (simulator uređaja): tačka ulaza. U M0 samo učitava i proverava konfiguraciju;
 * niti T_uredjaj i merenje dolaze u M1 (K10).
 */

#include "konfig.h"

#include <stdio.h>

int main(int argc, char** argv)
{
    KonfigPotrosaca k;
    char greska[256];
    if (!Konfig_Potrosac(argc, argv, &k, greska, sizeof(greska))) {
        fprintf(stderr, "Greska: %s\n\n%s", greska, Konfig_Uputstvo("Potrosac"));
        return 2;
    }
    printf("Potrosac: agregator %s:%u, uredjaji %u-%u, %u zahteva po uredjaju, snaga %u.%03u-%u.%03u kW\n",
           k.agregator.ip, static_cast<unsigned>(k.agregator.port), k.prvi_id, k.prvi_id + k.broj_uredjaja - 1,
           k.zahteva_po_uredjaju, k.snaga_min / 1000, k.snaga_min % 1000, k.snaga_max / 1000, k.snaga_max % 1000);
    printf("M0: konfiguracija je ucitana; T_uredjaj i merenje dolaze u M1.\n");
    return 0;
}
