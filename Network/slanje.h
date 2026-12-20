#pragma once
/**
 * @file slanje.h
 * Slanje na agregatoru (K8): jedna nit T_send uzima poruke iz izlaznog reda i šalje ih
 * neblokirajućim send() preko izlaznog bafera svake veze. Izvor: DIZAJN.md (Slanje bez
 * blokiranja, Ko zatvara soket, Uredno gašenje) i PODELA_RADA (K8, 5.4 i 5.5).
 *
 * Tok jednog kruga petlje:
 * 1. Uzima do 1.024 poruke iz izlaznog reda. Mrežnu poruku serijalizuje (Protokol_Serijalizuj)
 *    na kraj bafera njene veze. Bafer veze nastaje sa prvom porukom za tu vezu.
 * 2. Veze sa neposlatim bajtovima deli u grupe do FD_SETSIZE soketa. Svaku grupu proveri
 *    select()-om bez čekanja i šalje na soketima spremnim za pisanje dok send() ne vrati
 *    WSAEWOULDBLOCK. Početna grupa se menja svakog kruga, pa i poslednja grupa napreduje.
 * 3. Ako je ostalo neposlatih bajtova, čeka da neka veza postane spremna najviše 10 ms
 *    (Konst::TX_CEKANJE_MS), pa se vraća na izlazni red. Bez zaostatka čeka samo na red.
 *
 * Spor klijent: kada bafer veze pređe tx_max_b (64 KB) ili se ne isprazni za spor_ms (5 s),
 * T_send odbaci bafer, pozove shutdown(SD_BOTH) i probudi prijem (povratni poziv `probudi`,
 * za agregator Mreza_ProbudiIoPovratno). Lokalni shutdown() ne budi select() u T_io, pa je
 * buđenje neophodno: T_io tada pokuša recv(), dobije WSAESHUTDOWN i prijavi DISCONNECT.
 * Dalje poruke za tu vezu se odbacuju dok ne stigne ZATVORI.
 *
 * Interne poruke koje T_send prihvata:
 * - ZATVORI: odbacuje neposlato i zatvara soket (closesocket). Šalje se tačno jednom po vezi,
 *   tek kada je T_io već izbacila vezu iz svog skupa (posle DISCONNECT ili PARENT_DOWN, ili
 *   kada predaja veze T_io nije uspela). Soket za koji T_send nema bafer zatvara se odmah.
 * - PREKINI: šalje ono što je za vezu već stiglo, pa poziva shutdown() i budi prijem kao kod
 *   sporog klijenta. Za vezu koju T_io još čita, npr. odbijen dupli ID (PODELA 5.1, tačka 3):
 *   REGISTER_ACK(DUPLI_ID), pa PREKINI, a ZATVORI tek posle DISCONNECT-a.
 * Ostale interne poruke, neispravne poruke i poruke sa pogrešnim IdVeze.broj se odbacuju.
 *
 * Identitet veze: zapis veze nastaje sa prvom porukom za nju i ostaje i posle ZATVORI (stanje
 * ZATVORENA, bez bafera), sa poslednjim IdVeze.broj na tom soketu. Brojevi rastu (Mreza_NoviId),
 * pa poruka ili ZATVORI sa brojem koji nije veći od zapamćenog pripada staroj vezi i odbacuje
 * se, iako je Windows možda isti handle već dao novoj vezi. Veći broj znači novu vezu na istom
 * handle-u. Zapisa ima najviše koliko je različitih vrednosti soketa bilo u upotrebi.
 *
 * Gašenje (PODELA 5.5, korak 4): kada T_send vidi zatvoren izlazni red (T_obrada ga zatvara u
 * koraku 3) ili Slanje_Zaustavi, ima gasenje_ms (1 s) da pošalje ostatak reda i bafere. Izlazi
 * čim je sve poslato ili kada rok istekne. Posle roka iz reda obrađuje još samo ZATVORI, da
 * soketi koje je T_io već predala ne bi ostali otvoreni. Sokete sa kojih T_io još čita ne
 * zatvara: njih zatvara T_io po Mreza_ZaustaviIo.
 */

#include "bajt_bafer.h"
#include "mapa_veza.h"
#include "red.h"

/// Povratni poziv kojim T_send budi prijem posle shutdown(). Poziva se iz niti T_send.
typedef void (*Slanje_Probudi)(void* kontekst);

/// Podesiva ograničenja. Slanje_Podrazumevano daje vrednosti iz konstante.h.
struct SlanjePodesavanja {
    uint32_t       tx_max_b;    ///< bafer veze veći od ovoga -> spor klijent
    uint32_t       spor_ms;     ///< bafer koji se ne isprazni toliko dugo -> spor klijent
    uint32_t       gasenje_ms;  ///< koliko T_send prazni red i bafere pri gašenju
    Slanje_Probudi probudi;     ///< nullptr: niko se ne budi (npr. Potrošač bez T_io)
    void*          kontekst;    ///< argument za probudi
};

/// Stanje izlaza jedne veze.
enum class StanjeTx : uint8_t {
    AKTIVNA,    ///< šalje se normalno
    ZA_PREKID,  ///< stigao je PREKINI: posle pražnjenja bafera shutdown()
    PREKINUTA,  ///< posle shutdown(): sve za vezu se odbacuje do ZATVORI
    ZATVORENA   ///< soket je zatvoren; zapis čuva broj veze (Identitet veze iznad)
};

/// Izlaz jedne veze. Koristi ga samo T_send.
struct VezaTx {
    IdVeze    id;
    BajtBafer tx;      ///< serijalizovani bajtovi koje send() još nije primio
    uint64_t  od_ms;   ///< GetTickCount64() kada je bafer poslednji put postao neprazan
    StanjeTx  stanje;
};

/// Stanje T_send-a. Polja su unutrašnja; koristiti funkcije ispod.
struct Slanje {
    Red*              izlaz;
    SlanjePodesavanja pod;
    HANDLE            nit;
    volatile LONG     stop;       ///< Slanje_Zaustavi: počinje rok za gašenje
    bool              pokrenuto;

    // Sledeća polja menja samo nit T_send.
    MapaVeza  mapa;               ///< soket -> VezaTx*
    VezaTx**  veze;               ///< svi zapisi, i zatvorenih veza, bez reda
    VezaTx**  cekaju;             ///< pomoćni niz: veze sa neposlatim bajtovima u ovom krugu
    uint32_t  broj_veza;          ///< broj zapisa u nizu veze
    uint32_t  otvorenih;          ///< zapisi koji nisu ZATVORENA
    uint32_t  kapacitet_veza;     ///< dužina oba niza
    uint32_t  rotacija;           ///< početna grupa za sledeći krug

    // Brojači za ispis i testove (Interlocked).
    volatile LONG64 poruka;               ///< poruka serijalizovano u bafere
    volatile LONG64 bajtova;              ///< bajtova koje je send() primio
    volatile LONG64 zatvoreno;            ///< soketa zatvoreno na ZATVORI
    volatile LONG64 prekinuto_sporih;     ///< spori klijenti (tx_max_b ili spor_ms)
    volatile LONG64 prekinuto_na_zahtev;  ///< izvršeni PREKINI
    volatile LONG64 gresaka_slanja;       ///< send() je vratio grešku; veza je prekinuta
    volatile LONG64 odbaceno;             ///< poruke koje nisu ni ušle u bafer
    volatile LONG64 nema_memorije;        ///< bafer ili zapis veze nije mogao da se proširi
    volatile LONG64 neposlato_b;          ///< bajtova ostalo u baferima posle roka za gašenje
    volatile LONG   veza_tx;              ///< otvorenih veza sa zapisom na kraju kruga
    volatile LONG   sa_podacima;          ///< veza sa neposlatim bajtovima na kraju kruga
    volatile LONG   najvise_sa_podacima;  ///< najveći broj takvih veza od pokretanja
};

/// Vrednosti brojača. Svaki brojač se čita atomski, ali zajedno nisu presek iz istog
/// trenutka: T_send ih menja i dok se čitaju.
struct SlanjeBrojaci {
    uint64_t poruka;
    uint64_t bajtova;
    uint64_t zatvoreno;
    uint64_t prekinuto_sporih;
    uint64_t prekinuto_na_zahtev;
    uint64_t gresaka_slanja;
    uint64_t odbaceno;
    uint64_t nema_memorije;
    uint64_t neposlato_b;
    uint32_t veza;
    uint32_t sa_podacima;
    uint32_t najvise_sa_podacima;
};

/// Podrazumevana podešavanja: Konst::TX_MAX_B, TX_SPOR_MS, GASENJE_SLANJE_MS, bez buđenja.
SlanjePodesavanja Slanje_Podrazumevano();

/// Pokreće T_send nad izlaznim redom (red mora živeti dok se ne pozove Slanje_Oslobodi).
/// `pod` = nullptr znači Slanje_Podrazumevano(). Vraća false pri neispravnim argumentima ili
/// grešci; tada je Slanje_Oslobodi bezbedan.
bool Slanje_Pokreni(Slanje* s, Red* izlaz, const SlanjePodesavanja* pod);

/// Korak 4 gašenja: zatvara izlazni red (ako ga T_obrada već nije zatvorila), čeka da T_send
/// pošalje ostatak najviše gasenje_ms i da izađe. Bezbedno dvaput. Posle ovoga T_send više ne
/// poziva `probudi`, pa se tek tada sme osloboditi prijem (Mreza_Oslobodi).
void Slanje_Zaustavi(Slanje* s);

/// Zaustavlja nit ako još radi i oslobađa bafere i zapise. Sokete ne zatvara: soketi bez
/// ZATVORI pripadaju T_io. Posle ovoga `s` se može ponovo pokrenuti.
void Slanje_Oslobodi(Slanje* s);

/// Popunjava `b` trenutnim vrednostima brojača.
void Slanje_Brojaci(Slanje* s, SlanjeBrojaci* b);
