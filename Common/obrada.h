#pragma once
/**
 * @file obrada.h
 * Pravila budžeta jednog agregatora (A4, A5): registracija, zahtevi za snagu, upiti ka
 * roditelju, vraćanje snage, STATUS, rokovi, prekidi veza i gašenje. Izvor: DIZAJN.md (Stanje
 * agregatora i invarijanta, Obrada zahteva, Rokovi po dubini stabla, Prekid veze) i PODELA_RADA
 * 5.1–5.5.
 *
 * Obrada ne zna za niti, sokete ni sat. Prima jedan događaj i tekuće vreme, menja stanje i
 * stavlja poruke u izlazni red. Zato se sva pravila testiraju bez mreže. Stanje koristi samo nit
 * T_obrada, pa mu ne treba zaključavanje. Telo te niti je Obrada_Petlja.
 *
 * Oznake su iz dizajna: B budžet, H odobrio roditelj, U odobreno klijentima (i u karantinu),
 * R traženo od roditelja, W zbir liste čekanja. Posle svakog događaja mora da važi
 * U <= H, H + R <= B i U + W <= H + R.
 *
 * Prekidi:
 * - DISCONNECT: zahtevi i odobrenja klijenta se brišu, a njegova snaga ostaje u U još 2 s.
 * - Gubitak roditelja (PARENT_DOWN ili REVOKE): sve dodele se poništavaju, H = U = R = W = 0, a
 *   klijenti dobijaju REVOKE. Podređenom agregatoru se i prekida veza, jer bi se sa REVOKE mogle
 *   mimoići poruke koje je već poslao.
 * - Ponovno povezivanje se traži tek 2 s posle PARENT_DOWN, da stari korisnici u podstablu
 *   prestanu da troše pre novih odobrenja.
 * - Za svaki DISCONNECT i PARENT_DOWN šalje se tačno jedan ZATVORI.
 */

#include "hashmap.h"
#include "karantin.h"
#include "lista.h"
#include "red.h"
#include "tipovi.h"
#include "trag.h"

struct ObradaPodesavanja {
    uint32_t id;                   ///< ID ovog agregatora
    SnagaW   budzet;               ///< B
    uint32_t prag_viska_procenat;  ///< višak se vraća kada je H - U veće od ovog dela B (0–100)
    uint32_t trag_najvise;         ///< koliko zahteva pamti trag za T2; 0 = bez praćenja
};

/// Vrednost u HM1: registrovan uređaj ili podređeni agregator.
struct Klijent {
    IdVeze   veza;
    Uloga    uloga;
    uint32_t id;
    SnagaW   odobreno;         ///< ukupno odobreno ovom klijentu
    uint32_t poslednji_req_id; ///< req_id raste, pa manji ili jednak znači ponovljen zahtev
    bool     iskljucen;        ///< poslat mu je PREKINI: čeka DISCONNECT, ne broji se i ne drži ID
};

/// Zahtev klijenta. U listi čekanja stoji dok snaga ne stigne ili dok ne bude odbijen.
struct ZahtevKlijenta {
    IdVeze   veza;
    uint32_t id_klijenta;
    uint32_t req_id;
    SnagaW   snaga;
    uint64_t rok_ms;     ///< vreme prijema + rok_ms iz poruke
    uint32_t up_req_id;  ///< upit poslat zbog ovog zahteva; 0 ako nije poslat
    bool     cekao;
};

/// Vrednost u HM3: upit naviše koji čeka odgovor roditelja.
struct UpitNavise {
    SnagaW   trazeno;
    uint64_t rok_ms;   ///< rok zahteva zbog kog je upit poslat
    bool     istekao;  ///< više nije u R; zapis čeka samo da prepozna zakasneli odgovor
};

/// Brojači za ispis i testove.
struct ObradaBrojaci {
    uint64_t odobreno;                ///< zahteva
    uint64_t odbijeno;                ///< zahteva
    uint64_t upita;                   ///< poslatih POWER_REQ naviše
    uint64_t isteklih_upita;          ///< upita na koje roditelj nije odgovorio do roka
    uint64_t gresaka_protokola;       ///< poruke koje pravila sadržaja ne dozvoljavaju
    uint64_t odbijenih_registracija;  ///< roditelj je odgovorio DUPLI_ID
    uint64_t prekrsaja;               ///< događaji posle kojih invarijante nisu važile; mora biti 0
};

struct Obrada {
    ObradaPodesavanja  pod;
    uint64_t           H;
    uint64_t           U;
    uint64_t           R;
    uint64_t           W;
    HashMap            klijenti;    ///< HM1: soket → Klijent
    HashMap            odobrenja;   ///< HM2: (broj veze, req_id) → SnagaW; samo za uređaje
    HashMap            upiti;       ///< HM3: up_req_id → UpitNavise
    Lista              cekanje;     ///< ZahtevKlijenta, od najstarijeg
    Karantin           karantin;    ///< snaga prekinutih veza, uračunata u U
    uint64_t           rezerva_karantina;  ///< iznos u U za koji nije bilo memorije u redu
    uint64_t           rezerva_do_ms;      ///< istek poslednjeg takvog iznosa
    IdVeze             roditelj;
    StanjeRegistracije stanje_roditelja;
    uint32_t           parent_id;          ///< iz REGISTER_ACK; važi dok je veza AKTIVNA
    uint32_t           poslednji_up_req_id;  ///< ne vraća se na 0 ni posle ponovnog povezivanja
    IdVeze             stara_veza;           ///< prekinuta veza ka roditelju
    uint64_t           povezi_od_ms;         ///< od tada sme ponovno povezivanje
    bool               ceka_povezivanje;     ///< teče 2 s posle PARENT_DOWN
    bool               povezi_se;            ///< 2 s je prošlo, a signal još nije preuzet
    uint32_t           br_uredjaja;
    uint32_t           br_dece;
    uint32_t           tickova;            ///< od poslednjeg STATUS-a
    Trag               trag;
    ObradaBrojaci      brojaci;
};

/// Priprema stanje bez klijenata i bez roditelja (H = U = R = W = 0). Vraća false ako nema
/// memorije; tada je struktura u praznom stanju.
bool Obrada_Inicijalizuj(Obrada* o, const ObradaPodesavanja* pod);

/// Oslobađa memoriju i vraća strukturu u prazno stanje. Sme se pozvati više puta.
void Obrada_Oslobodi(Obrada* o);

/// Obrađuje jedan događaj i stavlja odgovore, upite i STATUS u `izlaz`. `sada_ms` je
/// GetTickCount64(). Posle svakog događaja proverava tri nejednakosti, a zbirove iz mapa u Debug
/// verziji posle svakog događaja, u Release samo na TICK. Prekršaj se broji, a u Debug verziji
/// prekida program (assert).
void Obrada_Obradi(Obrada* o, const Poruka* ulaz, uint64_t sada_ms, Red* izlaz);

/// Da li treba ponovo otvoriti vezu ka roditelju. Vraća true tačno jednom po prekidu i u `stara`
/// upisuje prekinutu vezu. Zove se posle svakog događaja.
bool Obrada_PreuzmiPovezivanje(Obrada* o, IdVeze* stara);

/// Signal niti T_roditelj (u Agregatoru poziva Roditelj_PonovoPovezi).
typedef void (*PonovnoPovezivanje)(void* kontekst, const IdVeze* stara);

/// Telo niti T_obrada: obrađuje događaje iz `ulaz` do SHUTDOWN-a, zatim zatvara `izlaz`, da T_send
/// posle poslednje poruke može da završi. Stanje `o` posle toga ostaje za čitanje.
void Obrada_Petlja(Obrada* o, Red* ulaz, Red* izlaz, PonovnoPovezivanje povezi, void* kontekst);

/// Da li važe sve invarijante i da li se U, W i R slažu sa HM1, HM2, karantinom, listom čekanja i
/// HM3. Ne menja stanje.
bool Obrada_ProveriInvarijante(Obrada* o);
