#pragma once
/**
 * @file bajt_bafer.h
 * Proširivi bafer bajtova (K8). T_send ima po jedan za svaku vezu: serijalizovane poruke se
 * dopisuju na kraj, a send() šalje sa početka koliko soket primi (DIZAJN.md: Strukture
 * podataka, Slanje bez blokiranja).
 *
 * Neposlati bajtovi su uvek u jednom neprekinutom delu niza, pa jedan send() može da ih
 * pošalje sve. Dodaj po potrebi pomera neposlate bajtove na početak niza ili udvostručuje niz.
 * Kada se bafer isprazni, a niz je veći od BAJT_BAFER_ZADRZI_B, niz se oslobađa, da veza koja je
 * jednom imala veliki zaostatak ne bi zauvek držala tu memoriju.
 *
 * Bafer nije bezbedan za istovremeni pristup iz više niti: koristi ga samo T_send.
 */

#include <stdint.h>

/// Najveći niz koji ostaje alociran kada se bafer isprazni.
constexpr uint32_t BAJT_BAFER_ZADRZI_B = 4096;

struct BajtBafer {
    uint8_t* podaci;     ///< niz dužine kapacitet ili nullptr
    uint32_t kapacitet;  ///< dužina niza
    uint32_t pocetak;    ///< indeks prvog neposlatog bajta
    uint32_t duzina;     ///< broj neposlatih bajtova
};

/// Prazan bafer bez niza. Niz se alocira pri prvom BajtBafer_Dodaj.
void BajtBafer_Inicijalizuj(BajtBafer* b);

/// Oslobađa niz i vraća bafer u stanje posle BajtBafer_Inicijalizuj. Sme se pozvati više puta.
void BajtBafer_Oslobodi(BajtBafer* b);

/// Dopisuje `n` bajtova iz `izvor` na kraj. Vraća false ako alokacija ne uspe ili bi ukupna
/// dužina prešla UINT32_MAX; tada se bafer ne menja. Za n = 0 vraća true i ništa ne menja.
bool BajtBafer_Dodaj(BajtBafer* b, const uint8_t* izvor, uint32_t n);

/// Pokazivač na prvi neposlati bajt; važi do sledećeg Dodaj, Ukloni, Isprazni ili Oslobodi.
/// Za prazan bafer vraća nullptr.
const uint8_t* BajtBafer_Podaci(const BajtBafer* b);

/// Broj neposlatih bajtova.
uint32_t BajtBafer_Duzina(const BajtBafer* b);

/// Uklanja najviše `n` bajtova sa početka (posle send() koji je poslao n bajtova).
/// Kada bafer postane prazan, pocetak se vraća na 0, a niz veći od BAJT_BAFER_ZADRZI_B se
/// oslobađa.
void BajtBafer_Ukloni(BajtBafer* b, uint32_t n);

/// Odbacuje sve neposlate bajtove, uz isto pravilo o zadržavanju niza kao BajtBafer_Ukloni.
void BajtBafer_Isprazni(BajtBafer* b);
