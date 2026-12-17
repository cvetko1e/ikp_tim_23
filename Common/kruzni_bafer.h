#pragma once
/**
 * @file kruzni_bafer.h
 * Fiksni kružni bafer bajtova (K3). Svaka veza u T_io ima jedan: recv() upisuje bajtove,
 * a Protokol_Izvuci() iz njega vadi cele poruke (DIZAJN.md: Kratak opis, Strukture podataka).
 *
 * Kapacitet se zadaje pri inicijalizaciji i ne menja se. Bafer nije bezbedan za istovremeni
 * pristup iz više niti: koristi ga samo nit koja je vlasnik veze.
 */

#include <stdint.h>

struct KruzniBafer {
    uint8_t* podaci;     ///< niz dužine kapacitet
    uint32_t kapacitet;  ///< ukupan broj bajtova
    uint32_t pocetak;    ///< indeks prvog nepročitanog bajta
    uint32_t popunjeno;  ///< broj nepročitanih bajtova
};

/// Alocira niz od `kapacitet` bajtova (kapacitet > 0). Vraća false ako je kapacitet 0
/// ili alokacija ne uspe; tada je struktura u praznom stanju.
bool KruzniBafer_Inicijalizuj(KruzniBafer* kb, uint32_t kapacitet);

/// Oslobađa niz i vraća strukturu u prazno stanje (sva polja 0). Sme se pozvati više puta.
void KruzniBafer_Oslobodi(KruzniBafer* kb);

/// Prazni bafer bez oslobađanja memorije.
void KruzniBafer_Isprazni(KruzniBafer* kb);

/// Broj nepročitanih bajtova.
uint32_t KruzniBafer_Popunjeno(const KruzniBafer* kb);

/// Broj bajtova koji još mogu da se upišu.
uint32_t KruzniBafer_Slobodno(const KruzniBafer* kb);

/// Upisuje najviše `n` bajtova iz `izvor` na kraj. Vraća koliko je upisano
/// (manje od n ako nema mesta; 0 ako je bafer pun).
uint32_t KruzniBafer_Upisi(KruzniBafer* kb, const uint8_t* izvor, uint32_t n);

/// Kopira najviše `n` bajtova u `odrediste`, počev od `pomeraj` bajtova od početka,
/// bez uklanjanja. Vraća broj kopiranih (0 ako je pomeraj >= popunjeno).
uint32_t KruzniBafer_Zaviri(const KruzniBafer* kb, uint32_t pomeraj, uint8_t* odrediste, uint32_t n);

/// Čita i uklanja najviše `n` bajtova sa početka. Vraća broj pročitanih.
uint32_t KruzniBafer_Procitaj(KruzniBafer* kb, uint8_t* odrediste, uint32_t n);

/// Uklanja najviše `n` bajtova sa početka bez kopiranja. Vraća broj uklonjenih.
uint32_t KruzniBafer_Preskoci(KruzniBafer* kb, uint32_t n);

/// Za recv() direktno u bafer: vraća pokazivač na najveći neprekinuti slobodan deo posle
/// poslednjeg upisanog bajta i njegovu dužinu u *duzina (0 i nullptr ako je bafer pun).
/// Posle recv() pozvati KruzniBafer_PotvrdiUpis sa brojem primljenih bajtova.
uint8_t* KruzniBafer_SlobodanDeo(KruzniBafer* kb, uint32_t* duzina);

/// Potvrđuje da je `n` bajtova upisano u deo koji je vratio KruzniBafer_SlobodanDeo.
/// Ako je n veće od slobodnog prostora, upisuje se samo koliko staje.
void KruzniBafer_PotvrdiUpis(KruzniBafer* kb, uint32_t n);
