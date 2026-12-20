#pragma once
/**
 * @file uredjaj.h
 * Jedan simulirani uređaj Potrošača: nit T_uredjaj (K10). Izvor: DIZAJN.md (Rokovi po dubini
 * stabla, Prekid veze, Uredno gašenje) i PODELA_RADA (K10, 5.1, 5.3, 5.4, T1–T4).
 *
 * Tok niti:
 *  1. Povezuje se na agregator i šalje REGISTER (uređaj, svoj id, budžet 0). Veza je aktivna tek
 *     posle REGISTER_ACK sa statusom PRIHVACEN (PODELA 5.1). Posle DUPLI_ID čeka
 *     `pauza_posle_odbijanja_ms` (2 s), a posle neuspelog povezivanja `pauza_povezivanja_ms`
 *     (1 s). Posle `najvise_pokusaja` uzastopnih neuspeha odustaje.
 *  2. Kada je registrovan ili je odustao, jednom poveća `*spremnih` (registrovan i `*registrovanih`)
 *     i čeka zajednički `start`. I dok čeka, čita poruke sa veze.
 *  3. Za svaki zahtev šalje POWER_REQ sa sledećim req_id. req_id kreće od 1 i strogo raste i
 *     preko ponovnih povezivanja, pa je par (id uređaja, req_id) jedinstven u celom testu, a na
 *     svakoj vezi req_id strogo raste (PODELA 5.2). Snaga je slučajna u [snaga_min, snaga_max].
 *     Odgovor čeka najviše `cekanje_ms` (rok + MARGINA = 5.300 ms) i za to vreme čita sve poruke.
 *     Bez odgovora zahtev je IZGUBLJEN.
 *  4. Odobrenu snagu drži `zadrzavanje_ms`, sve vreme čitajući poruke, pa šalje RELEASE(req_id).
 *     REVOKE ili gubitak veze prekidaju korišćenje snage i tada se RELEASE ne šalje
 *     (PODELA 5.4: uređaj prekida korišćenje snage pri REVOKE ili gubitku veze).
 *  5. Odobrenje koje stigne posle isteka čekanja broji se kao zakasnelo, a snaga se odmah vraća
 *     sa RELEASE, jer je agregator već upisao dodelu. Drugi odgovor na isti req_id je duplikat.
 *  6. Posle gubitka veze zahtev koji čeka je PREKINUT. Pre sledećeg zahteva uređaj se ponovo
 *     povezuje i registruje (korak 1).
 *  7. Kraj: kada pošalje sve zahteve, uređaj vraća snagu koju još drži (RELEASE) i zatvara soket.
 *     Pre FIN-a najviše 1 s čeka zakasnele odgovore na izgubljene zahteve sa trenutne veze, da bi
 *     zakasnelo odobrenje mogao da vrati.
 *     Na `stop` (q ili Ctrl+C) ne šalje nove zahteve ni RELEASE, prekida čekanje (najviše
 *     100 ms) i zatvara soket. Zahtev koji je tada čekao odgovor je PREKINUT, a neposlati ostaju
 *     NEPOSLAT. Izuzetak je connect() u toku: Soket_Povezi čeka do `povezivanje_ms` (1 s) i
 *     ne prati stop, pa gašenje dok agregator nije dostupan traje do 1 s.
 *  8. Zahtev se broji kao poslat tek kada je bar deo poruke predat soketu. Slanje koje 5 s ne
 *     napreduje (agregator ne čita) zatvara vezu.
 *
 * Spor klijent (`spor`, PODELA T4-K1 i T4-Z): prvi zahtev uređaj obradi normalno i odobrenu
 * snagu zadrži. Zatim bez čitanja pošalje sve ostale zahteve jedan za drugim i `spor_ms` ne čita
 * ništa, pa odgovori, a i eventualni REVOKE, čekaju u baferima. Agregator ga tada odvaja kao
 * sporog klijenta (izlazni bafer > 64 KB ili 5 s bez pražnjenja). Posle pauze uređaj pročita sve
 * što je stiglo (dok veza ne pukne ili 1 s ništa ne stigne) i obradi kao u koracima 3–6. Vreme
 * kada je video REVOKE ostaje u `kraj_ms`, za merenje preklapanja iz 5.4.
 * Spor uređaj pre connect() postavlja SO_RCVBUF na 4 KB. Bez toga Windows sam povećava prijemni
 * bafer, pa i desetine hiljada nepročitanih odgovora stanu u kernel i agregator ništa ne vidi.
 * I ovako u kernelu (oba kraja) stane oko 5.000 odgovora, pa uređaj mora da pošalje više
 * zahteva: izmereno sa A5 i spor_ms 10 s, 5.000 zahteva nije dovoljno, a od 5.300 jeste.
 *
 * Svaka nit menja samo svoj Uredjaj. Glavna nit čita zapise i statistiku tek kada se nit završi.
 */

#include "konfig.h"
#include "kruzni_bafer.h"
#include "tipovi.h"

/// Konačan ishod jednog zahteva.
enum class IshodZahteva : uint8_t {
    NEPOSLAT  = 0,  ///< nije poslat (gašenje ili uređaj nije uspeo da se poveže)
    CEKA      = 1,  ///< poslat, odgovor još nije stigao (samo dok nit radi)
    ODOBREN   = 2,
    ODBIJEN   = 3,  ///< razlog je u ZapisZahteva::razlog
    IZGUBLJEN = 4,  ///< odgovor nije stigao za cekanje_ms (mora ih biti 0 u T1)
    PREKINUT  = 5   ///< veza je pukla ili je počelo gašenje pre odgovora
};

/// Ime ishoda za ispis i CSV, npr. "ODOBREN". Za nepoznatu vrednost vraća "?".
const char* Ishod_Ime(IshodZahteva ishod);

/// Zapis jednog zahteva. Uređaj ima niz od `zahteva` zapisa; zapis sa indeksom i pripada
/// req_id = i + 1. Vremena su GetTickCount64() u ms, isti sat koji čvorovi koriste u tragu
/// (T2), pa se zapisi uređaja i agregatora na istoj mašini mogu porediti.
struct ZapisZahteva {
    uint32_t     req_id;        ///< 0 dok zahtev nije poslat
    SnagaW       snaga;         ///< traženo
    IshodZahteva ishod;
    Razlog       razlog;        ///< razlog iz POWER_RESP; OK za odobren i kada odgovora nije bilo
    bool         zakasneo;      ///< odgovor je stigao posle isteka čekanja (ishod ostaje IZGUBLJEN)
    bool         opozvan;       ///< REVOKE je stigao dok je uređaj koristio ovu snagu
    uint64_t     poslat_ms;     ///< kada je POWER_REQ predat soketu; 0 ako nije poslat
    uint64_t     odgovor_ms;    ///< kada je pročitan odgovor (i zakasneli); 0 ako ga nije bilo
    uint64_t     kraj_ms;       ///< kada je uređaj prestao da koristi odobrenu snagu (RELEASE,
                                ///< REVOKE, gubitak veze ili gašenje); 0 ako nije koristio snagu
    uint32_t     kasnjenje_us;  ///< QPC od slanja do prijema odgovora; samo za ODOBREN i ODBIJEN
    uint64_t     qpc_slanja;    ///< interno: QueryPerformanceCounter pri slanju
};

/// Brojači jednog uređaja. Izveštaj ih sabira za sve uređaje.
struct StatistikaUredjaja {
    uint32_t poslato;              ///< poslatih POWER_REQ
    uint32_t odobreno;
    uint32_t odbijeno;
    uint32_t odbijeno_po_razlogu[6];  ///< indeks je vrednost Razlog (OK se ne koristi)
    uint32_t izgubljeno;           ///< bez odgovora za cekanje_ms
    uint32_t prekinuto;            ///< veza pukla ili gašenje pre odgovora
    uint32_t neposlato;
    uint32_t zakasnelo;            ///< odgovori na već izgubljene zahteve
    uint32_t duplikata;            ///< ponovljeni odgovori na isti req_id
    uint32_t nepoznatih;           ///< odgovori na req_id koji ova veza nije poslala
    uint32_t revoke;               ///< primljenih REVOKE
    uint32_t opozvano;             ///< zahteva čija je snaga opozvana dok se koristila
    uint32_t release;              ///< poslatih RELEASE
    uint32_t neocekivanih;         ///< poruke koje uređaj ne sme da primi (POWER_REQ, STATUS, ...)
    uint32_t gresaka_protokola;    ///< neispravan format sa agregatora (veza se zatim zatvara)
    uint32_t registracija;         ///< uspešnih registracija (prva i ponovne)
    uint32_t odbijenih_registracija;  ///< REGISTER_ACK sa DUPLI_ID
    uint32_t neuspelih_povezivanja;   ///< neuspeli connect() ili registracija bez odgovora
    uint32_t prekida_veze;         ///< koliko puta je aktivna veza pukla
};

/// Podešavanja zajednička svim uređajima jednog kruga. Pravi ih glavna nit i ne menja dok niti rade.
struct UredjajPodesavanja {
    uint32_t zahteva;                   ///< zahteva po uređaju (≥ 1)
    SnagaW   snaga_min;                 ///< 0 < snaga_min ≤ snaga_max
    SnagaW   snaga_max;
    uint32_t zadrzavanje_ms;            ///< koliko se drži odobrena snaga
    uint32_t rok_ms;                    ///< rok_ms u POWER_REQ
    uint32_t cekanje_ms;                ///< koliko uređaj čeka odgovor (rok_ms + MARGINA)
    bool     spor;                      ///< režim sporog klijenta (vidi opis na vrhu)
    uint32_t spor_ms;                   ///< koliko spor uređaj ne čita
    uint32_t povezivanje_ms;            ///< najduže čekanje jednog connect()
    uint32_t ack_ms;                    ///< najduže čekanje REGISTER_ACK
    uint32_t pauza_povezivanja_ms;      ///< posle neuspelog povezivanja (1 s)
    uint32_t pauza_posle_odbijanja_ms;  ///< posle DUPLI_ID (2 s, PODELA 5.1)
    uint32_t najvise_pokusaja;          ///< uzastopnih neuspeha pre odustajanja (≥ 1)
    uint32_t krug;                      ///< redni broj kruga; menja seme slučajne snage
    HANDLE   start;                     ///< manual-reset: zajednički početak zahteva
    HANDLE   stop;                      ///< manual-reset: gašenje
    volatile LONG* spremnih;            ///< +1 kada je uređaj registrovan ili je odustao
    volatile LONG* registrovanih;       ///< +1 pri prvoj uspešnoj registraciji
    int64_t  qpc_frekvencija;           ///< QueryPerformanceFrequency
};

/// Podrazumevana podešavanja iz konstante.h: cekanje = rok + MARGINA, pauze 1 s i 2 s,
/// connect 1 s, ACK 2 s, 10 pokušaja, spor_ms 10 s, QPC frekvencija. Handle-ove i brojače
/// popunjava pozivalac.
UredjajPodesavanja Uredjaj_Podrazumevano();

/// Jedan uređaj. Polja posle `stat` su interna stanja niti.
struct Uredjaj {
    const UredjajPodesavanja* pod;
    AdresaIpPort       adresa;
    uint32_t           id;
    ZapisZahteva*      zapisi;   ///< pod->zahteva zapisa, indeks = req_id - 1
    StatistikaUredjaja stat;
    HANDLE             nit;      ///< nullptr dok nit nije pokrenuta

    // Interno (samo nit uređaja):
    SOCKET      soket;
    KruzniBafer rx;
    bool        registrovan;     ///< veza je aktivna (stigao je REGISTER_ACK PRIHVACEN)
    bool        kraj;            ///< uređaj je poslao FIN (uredan kraj); ništa se više ne šalje
    int         ack;             ///< status pristiglog REGISTER_ACK, -1 dok ga nema
    uint32_t    poslednji_req;   ///< poslednji poslat req_id (0 = nijedan)
    uint32_t    prvi_req;        ///< prvi req_id poslat na trenutnoj vezi; odgovori na manje
                                 ///< req_id (stare veze) su nepoznati
    uint32_t    cekaju;          ///< koliko zapisa je u stanju CEKA
    uint32_t    drzi;            ///< koliko odobrenih zahteva trenutno koristi snagu
                                 ///< (ODOBREN i kraj_ms == 0)
    uint32_t    slucajno;        ///< stanje generatora slučajnih brojeva
};

/// Priprema uređaj: zauzima zapise i RX bafer, ali ne pravi nit i ne otvara soket.
/// Vraća false ako nema memorije ili su argumenti neispravni; tada je uređaj u praznom stanju
/// i Uredjaj_Oslobodi je bezbedan.
bool Uredjaj_Inicijalizuj(Uredjaj* u, const UredjajPodesavanja* pod, const AdresaIpPort* adresa,
                          uint32_t id);

/// Pokreće nit uređaja (_beginthreadex, mali stek). Vraća false ako nit nije napravljena; tada
/// pozivalac mora sam da poveća *spremnih, jer ga nit neće povećati. Takav uređaj u izveštaju
/// ima sve zahteve NEPOSLAT (stat.neposlato = zahteva od Uredjaj_Inicijalizuj).
bool Uredjaj_Pokreni(Uredjaj* u);

/// Čeka da se nit završi (INFINITE) i zatvara njen handle. Bezbedno i kada nit nije pokrenuta.
/// Glavna nit Potrošača čeka niti u grupama do 64 sama, pa zatim zove ovo samo za zatvaranje.
void Uredjaj_Sacekaj(Uredjaj* u);

/// Oslobađa zapise i RX bafer i zatvara soket ako je ostao otvoren. Nit mora biti završena.
/// Bezbedno više puta.
void Uredjaj_Oslobodi(Uredjaj* u);
