#pragma once
/**
 * @file izvor_stanje.h
 * Stanje Izvora i pravila po kojima odobrava snagu korenu (A6). Ne zna za niti, sokete ni sat:
 * dobija jednu poruku i tekuće vreme i vraća odgovor, pa se testira bez mreže. Niti i soketi su u
 * Network/izvor.h (DIZAJN.md: Kratak opis, Prekid veze; PODELA_RADA 5.1, 5.2 i 5.4).
 *
 * Snaga Izvora je uvek podeljena na tri dela:
 *
 *     ukupno = dodeljeno korenu + karantin + slobodno
 *
 * Koren ne čeka: zahtev koji staje u slobodnu snagu odobrava se odmah, a ostali se odmah odbijaju
 * (razlog BUDZET). Kada pukne veza sa korenom, cela njegova dodela ostaje zauzeta još
 * Konst::KARANTIN_MS. Koren sme i pre toga ponovo da se prijavi, ali kreće od dodele 0.
 *
 * Izvor prihvata jedan agregator, koren. Drugi agregator dobija odbijenicu dok je koren povezan.
 *
 * Nije bezbedno za istovremeni pristup iz više niti: zaključava pozivalac.
 */

#include "karantin.h"
#include "stablo.h"
#include "tipovi.h"

/// Šta pozivalac radi sa vezom posle obrađene poruke.
enum class IzvorIshod : uint8_t {
    NASTAVI,           ///< nema odgovora
    ODGOVORI,          ///< poslati odgovor
    ODGOVORI_PREKINI,  ///< poslati odgovor, pa prekinuti vezu
    PREKINI            ///< greška protokola: prekinuti vezu bez odgovora
};

struct IzvorBrojaci {
    uint64_t odobreno;                ///< odobrenih zahteva
    uint64_t odbijeno;                ///< odbijenih zahteva
    uint64_t gresaka_protokola;       ///< nedozvoljenih poruka i poruka sa neispravnim sadržajem
    uint64_t odbijenih_registracija;  ///< agregatora odbijenih jer je koren već povezan
    uint64_t prekida;                 ///< prekida veze sa korenom
    uint64_t prekrsaja;               ///< koliko puta je zauzeto bilo veće od ukupno; mora biti 0
};

struct IzvorStanje {
    SnagaW       ukupno;            ///< snaga koju Izvor ima
    uint64_t     dodeljeno;         ///< snaga koju trenutno drži povezani koren
    uint64_t     ceka_karantin;     ///< iznos za koji nije bilo memorije u karantinu; i on je zauzet
    Karantin     karantin;          ///< dodele ranijih veza korena
    Stablo       stablo;            ///< čvorovi iz STATUS poruka
    bool         koren_povezan;     ///< da li je neka veza registrovana kao koren
    uint32_t     koren_id;          ///< važi dok je koren_povezan
    uint32_t     poslednji_req_id;  ///< poslednji req_id na trenutnoj vezi korena
    IzvorBrojaci brojaci;
};

/// Priprema stanje u kome je sva snaga slobodna, a koren nije povezan. Vraća false ako nema
/// memorije; tada je struktura u praznom stanju.
bool IzvorStanje_Inicijalizuj(IzvorStanje* s, SnagaW ukupno);

/// Oslobađa memoriju i vraća strukturu u prazno stanje. Sme se pozvati više puta.
void IzvorStanje_Oslobodi(IzvorStanje* s);

/// Prva poruka sa veze koja još nije registrovana. Sme da bude samo REGISTER agregatora:
///  - ODGOVORI: veza je od sada koren, a `odgovor` je REGISTER_ACK sa prihvatanjem;
///  - ODGOVORI_PREKINI: koren je već povezan, a `odgovor` je REGISTER_ACK sa odbijanjem;
///  - PREKINI: druga poruka, uređaj ili ID van opsega agregatora.
IzvorIshod IzvorStanje_Registruj(IzvorStanje* s, const Poruka* p, Poruka* odgovor);

/// Poruka sa veze korena. POWER_REQ uvek dobija tačno jedan odgovor (ODGOVORI). RELEASE i STATUS
/// daju NASTAVI. Sve ostalo, req_id koji ne raste i povrat veći od dodele su greška protokola
/// (PREKINI); pozivalac tada prekida vezu i poziva IzvorStanje_PrekidKorena.
/// STATUS sa neispravnim ID-jem ili pogrešnim položajem korena se samo odbacuje i broji: mogao je
/// da ga pošalje bilo koji čvor u stablu, pa zbog njega ne treba prekidati koren.
IzvorIshod IzvorStanje_Obradi(IzvorStanje* s, const Poruka* p, uint64_t sada_ms, Poruka* odgovor);

/// Veza sa korenom je prekinuta: njegova dodela prelazi u karantin. Bez korena nema dejstvo.
void IzvorStanje_PrekidKorena(IzvorStanje* s, uint64_t sada_ms);

/// Oslobađa snagu kojoj je istekao karantin. Poziva se često, bar na svakih 100 ms, da bi i prikaz
/// bio tačan. POWER_REQ to radi i sam, neposredno pre odluke.
void IzvorStanje_Tick(IzvorStanje* s, uint64_t sada_ms);

/// Snaga koja ne može da se odobri: dodela korena i karantin.
uint64_t IzvorStanje_Zauzeto(const IzvorStanje* s);

/// Upisuje red sa stanjem Izvora (kW), a ispod njega stablo. Kapacitet, skraćivanje i rezultat su
/// kao kod Stablo_Prikaz.
size_t IzvorStanje_Prikaz(const IzvorStanje* s, uint64_t sada_ms, char* tekst, size_t kapacitet);
