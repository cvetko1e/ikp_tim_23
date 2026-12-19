#pragma once
/**
 * @file karantin.h
 * Red karantina (A2): snaga klijenata kojima je pukla veza. Koriste ga T_obrada u agregatoru i
 * T_prijem u Izvoru (DIZAJN.md: Obrada zahteva, korak 5, i Prekid veze; PODELA_RADA 5.4).
 *
 * Iznos iz karantina se i dalje računa kao zauzet. Pozivalac ga oduzima iz U tek kada ga
 * Karantin_SkiniIstekle vrati, a svaki iznos se vraća tačno jednom:
 *
 *     prekid veze:  Karantin_Dodaj(&k, odobreno_klijentu, GetTickCount64());
 *     TICK:         U -= Karantin_SkiniIstekle(&k, GetTickCount64());
 *
 * Trajanje je isto za sve zapise, pa je red sortiran po isteku i dovoljno je gledati njegov
 * početak. Ako se iznos ipak upiše sa ranijim vremenom od prethodnog, čeka da prethodni istekne,
 * pa ga red nikad ne oslobađa prerano.
 *
 * Nije bezbedan za istovremeni pristup iz više niti.
 */

#include "lista.h"
#include "tipovi.h"

struct Karantin {
    Lista    zapisi;       ///< FIFO, od najstarijeg
    uint64_t ukupno;       ///< zbir svih iznosa koji još čekaju, u W
    uint32_t trajanje_ms;  ///< koliko iznos čeka
};

/// Priprema prazan red u kome svaki iznos čeka `trajanje_ms` (u programima Konst::KARANTIN_MS).
void Karantin_Inicijalizuj(Karantin* k, uint32_t trajanje_ms);

/// Oslobađa memoriju i vraća strukturu u prazno stanje. Sme se pozvati više puta.
void Karantin_Oslobodi(Karantin* k);

/// Briše sve zapise bez vraćanja iznosa. Za gubitak roditelja, kada T_obrada ceo U postavlja na 0.
void Karantin_Isprazni(Karantin* k);

/// Upisuje iznos koji ističe u `sada_ms + trajanje_ms`; `sada_ms` je GetTickCount64(). Iznos 0
/// se ne upisuje i vraća se true. Vraća false ako nema memorije; tada iznos nije u karantinu i
/// pozivalac ne sme da ga oduzme iz U.
bool Karantin_Dodaj(Karantin* k, SnagaW iznos, uint64_t sada_ms);

/// Uklanja sve zapise kojima je isteklo vreme i vraća zbir njihovih iznosa (0 ako ih nema).
uint64_t Karantin_SkiniIstekle(Karantin* k, uint64_t sada_ms);

/// Zbir iznosa koji još čekaju. Za proveru da je U jednako zbiru aktivnih dodela i karantina.
uint64_t Karantin_Ukupno(const Karantin* k);

/// Broj zapisa koji još čekaju.
uint32_t Karantin_Broj(const Karantin* k);
