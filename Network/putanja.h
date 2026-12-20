#pragma once
/**
 * @file putanja.h
 * Putanja zahteva kroz stablo za stress test 2 (A7, PODELA_RADA T2). Spaja CSV Potrošača (K10)
 * sa tragovima čvorova (Common/trag.h) i za svaki odobren zahtev utvrđuje ko ga je odobrio:
 * ulazni agregator, koren ili Izvor. Koristi se posle merenja, u programu Putanje.
 *
 * Spajanje: zahtev uređaja je u tragu ulaznog agregatora pod (id uređaja, req_id). Ako je taj
 * čvor poslao upit, upit je u tragu roditelja pod (id čvora, up_req_id), i tako do korena. Izvor
 * ne vodi trag, pa se njegovo odobrenje vidi samo iz traga korena (odgovor_req_id).
 *
 * Poslat upit nije dovoljan: zahtev za to vreme može da dobije snagu koju je vratio drugi klijent
 * ili odgovor na drugi upit (grupa DRUGA_SNAGA). Zato svaki čvor koji je poslao upit mora da odobri
 * zahtev baš pri obradi odgovora na taj upit: odgovor_req_id je jednak up_req_id.
 *
 * Svi zapisi moraju da budu nađeni i „odobreno“, a vremena da se slažu: roditelj odlučuje posle
 * slanja zahteva, a najkasnije kada i dete. Vreme je GetTickCount64, pa svi programi moraju da rade
 * na istom računaru. Po vremenu se razlikuju i zapisi sa istim ključem, jer uređaji u svakom krugu
 * testa (--krugova) broje req_id od 1.
 *
 * Nije bezbedno za istovremeni pristup iz više niti.
 */

#include "hashmap.h"
#include "tipovi.h"
#include "uredjaj.h"

#include <stdio.h>

constexpr uint32_t PUTANJA_NAJVISE_CVOROVA = 16;  ///< dizajn računa na najviše oko 15 nivoa

/// Gde je zahtev završio.
enum class GrupaPutanje : uint8_t {
    LOKALNO     = 0,  ///< odobrio ulazni agregator iz svog H, bez čekanja
    MEDJUCVOR   = 1,  ///< odobrio čvor između ulaznog i korena
    KOREN       = 2,  ///< odobrio koren iz svog H
    IZVOR       = 3,  ///< i koren je morao da pošalje upit, a Izvor ga je odobrio
    POKRIVEN    = 4,  ///< čekao je snagu iz ranijeg upita ili RELEASE-a, pa nov upit nije poslat
    DRUGA_SNAGA = 5,  ///< upit je poslat, ali je zahtev odobren iz druge snage pre odgovora na njega
    BEZ_PUTANJE = 6,  ///< odobren, ali zapisi nedostaju ili se ne slažu
    ODBIJEN     = 7,
    ISTEKAO     = 8,  ///< odbijen sa razlogom ROK
    IZGUBLJEN   = 9,  ///< uređaj nije dobio odgovor na vreme
    PREKINUT    = 10  ///< veza je pukla ili je počelo gašenje pre odgovora
};

constexpr uint32_t BROJ_GRUPA = 11;

/// Ime grupe za ispis i CSV, npr. "koren". Za nepoznatu vrednost vraća "?".
const char* Grupa_Ime(GrupaPutanje grupa);

/// Jedan red iz traga čvora.
struct ZapisCvora {
    uint64_t vreme_ms;    ///< kada je čvor odlučio
    uint32_t cvor;
    uint32_t posiljalac;  ///< uređaj ili podređeni agregator
    uint32_t req_id;
    SnagaW   snaga;
    Razlog   razlog;      ///< OK = odobreno
    uint32_t up_req_id;   ///< 0 ako upit nije poslat
    bool     cekao;
    uint32_t odgovor_req_id;  ///< odgovor pri čijoj obradi je odobren; 0 = drugi događaj
    uint32_t sledeci;     ///< redni broj (od 1) prethodno dodatog zapisa sa istim ključem; 0 = nema
};

/// Jedan red iz CSV-a Potrošača i njegova putanja.
struct ZahtevUredjaja {
    uint32_t     krug;
    uint32_t     uredjaj;
    uint32_t     req_id;
    SnagaW       snaga;
    IshodZahteva ishod;
    Razlog       razlog;
    uint64_t     poslat_ms;
    uint64_t     odgovor_ms;    ///< 0 ako odgovora nije bilo
    uint32_t     kasnjenje_us;
    // Popunjava Putanje_Odredi.
    GrupaPutanje grupa;
    uint32_t     dubina;        ///< kroz koliko agregatora je prošao; 0 ako ulazni nije nađen
    uint32_t     zapisi[PUTANJA_NAJVISE_CVOROVA];  ///< redni brojevi zapisa, od ulaznog naviše
};

struct Putanje {
    uint32_t        koren_id;
    bool            stari_trag;  ///< učitan je i trag u starom formatu, bez odgovor_req_id
    ZapisCvora*     zapisi;
    uint32_t        br_zapisa;
    uint32_t        kap_zapisa;
    HashMap         indeks;  ///< (pošiljalac, req_id) → redni broj poslednjeg zapisa u `zapisi`
    ZahtevUredjaja* zahtevi;
    uint32_t        br_zahteva;
    uint32_t        kap_zahteva;
};

/// Priprema prazan skup. Vraća false ako nema memorije.
bool Putanje_Inicijalizuj(Putanje* p, uint32_t koren_id);

/// Oslobađa memoriju i vraća strukturu u prazno stanje. Sme se pozvati više puta.
void Putanje_Oslobodi(Putanje* p);

/// Dodaje jedan zapis čvora (polje `sledeci` popunjava sama). Vraća false ako nema memorije.
bool Putanje_DodajZapis(Putanje* p, const ZapisCvora* zapis);

/// Dodaje jedan zahtev uređaja, bez putanje. Vraća false ako nema memorije.
bool Putanje_DodajZahtev(Putanje* p, const ZahtevUredjaja* zahtev);

/// Dodaje ceo trag jednog čvora (fajl iz Trag_Sacuvaj). Pri grešci vraća false i u `greska`
/// upisuje fajl, red i razlog.
bool Putanje_UcitajTrag(Putanje* p, const char* putanja, char* greska, size_t kap);

/// Dodaje ceo CSV Potrošača (fajl iz Izvestaj_UpisiCsv). Greška je kao kod Putanje_UcitajTrag.
bool Putanje_UcitajPotrosac(Putanje* p, const char* putanja, char* greska, size_t kap);

/// Određuje putanju i grupu svih zahteva. Poziva se kada su svi fajlovi učitani.
/// Vraća nullptr za uspeh ili opis greške (ponovljen zahtev, nema memorije). Izveštaj važi samo
/// posle uspešnog poziva.
const char* Putanje_Odredi(Putanje* p);

/// Id ulaznog agregatora, ili 0 ako njegov zapis nije nađen.
uint32_t Putanje_UlazniCvor(const Putanje* p, const ZahtevUredjaja* zahtev);

/// Broj zahteva u grupi. `ulaz` 0 znači sve ulazne agregatore.
uint32_t Putanje_Broj(const Putanje* p, GrupaPutanje grupa, uint32_t ulaz);

/// Da li je svaki ulazni agregator koji je primio zahteve dao bar `najmanje` uzoraka u grupi.
/// Vraća false i kada nijedan ulazni agregator nije nađen ili kada neki odobren zahtev nema ulazni
/// zapis: tada podaci nisu potpuni, pa bi cela jedna grana mogla da nedostaje.
bool Putanje_CiljDostignut(const Putanje* p, GrupaPutanje grupa, uint32_t najmanje);

/// Ispisuje broj zahteva po grupama i, za svaki ulazni agregator, grupu i dubinu, kašnjenje
/// odobrenih zahteva (broj, p50, p95, p99, max). Vraća false ako nema memorije.
bool Putanje_IspisiIzvestaj(FILE* f, const Putanje* p);

/// Ispisuje trag jednog zahteva kroz sve nivoe, za svaki krug u kom postoji. Vraća broj nađenih.
uint32_t Putanje_IspisiZahtev(FILE* f, const Putanje* p, uint32_t uredjaj, uint32_t req_id);

/// Upisuje jedan red po zahtevu:
///   krug,uredjaj,req_id,snaga_w,ishod,razlog,kasnjenje_us,grupa,dubina,putanja
/// `putanja` su id-jevi čvorova od ulaznog naviše, npr. "4>3>1>0"; 0 je Izvor.
bool Putanje_UpisiCsv(const Putanje* p, const char* putanja);
