#pragma once
/**
 * @file trag.h
 * Zapis o svakom zahtevu za stress test 2 (A4, PODELA_RADA T2): ko je tražio, koliko, kakva je
 * odluka i koji je upit zbog toga poslat naviše. Zapisi susednih nivoa spajaju se tako što je
 * up_req_id deteta jednak req_id kod roditelja, uz id deteta kao pošiljaoca.
 *
 * Zapisi se čuvaju u memoriji zauzetoj unapred, a u fajl se upisuju posle merenja, da pisanje na
 * disk i alokacije ne bi uticali na kašnjenje. Kada se memorija popuni, novi zapisi se samo
 * broje. Nije bezbedno za istovremeni pristup iz više niti.
 */

#include "tipovi.h"

/// Jedan zahtev sa konačnom odlukom.
struct ZapisTraga {
    uint64_t vreme_ms;       ///< GetTickCount64() u trenutku odluke
    uint32_t id_posiljaoca;  ///< uređaj ili podređeni agregator
    uint32_t req_id;
    SnagaW   snaga;          ///< traženo
    Razlog   razlog;         ///< OK = odobreno
    bool     cekao;          ///< bio je u listi čekanja; uz up_req_id = 0 znači da nov upit nije trebao
    uint32_t up_req_id;      ///< upit poslat zbog ovog zahteva; 0 ako nije poslat
    uint32_t odgovor_req_id; ///< odgovor roditelja pri čijoj obradi je odobren; 0 = drugi događaj
};

struct Trag {
    ZapisTraga* zapisi;
    uint32_t    broj;
    uint32_t    najvise;   ///< za koliko zapisa ima mesta
    uint32_t    odbaceno;  ///< koliko zapisa nije stalo
};

/// Zauzima memoriju za `najvise` zapisa. 0 isključuje praćenje. Vraća false ako nema memorije;
/// tada je struktura u praznom stanju.
bool Trag_Inicijalizuj(Trag* t, uint32_t najvise);

/// Oslobađa memoriju i vraća strukturu u prazno stanje. Sme se pozvati više puta.
void Trag_Oslobodi(Trag* t);

/// Dodaje zapis. Kada nema mesta, samo povećava `odbaceno` (osim ako je praćenje isključeno).
void Trag_Dodaj(Trag* t, const ZapisTraga* zapis);

/// Upisuje sve zapise u CSV fajl sa zaglavljem, jedan red po zahtevu. `id_cvora` je čvor koji je
/// odlučivao. Poziva ga glavna nit Agregatora kada T_obrada završi. Vraća false ako fajl ne može
/// da se napravi ili upiše.
bool Trag_Sacuvaj(const Trag* t, uint32_t id_cvora, const char* putanja);
