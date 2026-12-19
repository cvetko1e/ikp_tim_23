#pragma once
/**
 * @file tipovi.h
 * Zajednički tipovi svih programa (K2): poruka koja putuje kroz ulazni i izlazni red,
 * tela mrežnih poruka, identitet veze, kodovi razloga, uloge i stanje registracije.
 * Izvor: DIZAJN.md (Format poruka) i PODELA_RADA (odeljak 3).
 * Common ne zavisi od Network.
 */

#include "platforma.h"

/// Snaga u vatima. Na mreži je uint32_t; zbirove računati u uint64_t (PODELA_RADA 5.2).
typedef uint32_t SnagaW;

/// Tip poruke. 1–7 su mrežne poruke. 100 i više su interne i nikad ne idu preko mreže.
enum class TipPoruke : uint16_t {
    NEPOZNATA    = 0,
    REGISTER     = 1,
    REGISTER_ACK = 2,
    POWER_REQ    = 3,
    POWER_RESP   = 4,
    RELEASE      = 5,
    STATUS       = 6,
    REVOKE       = 7,

    TICK         = 100,  ///< T_tajmer, svakih 100 ms
    DISCONNECT   = 101,  ///< T_io: pukla veza sa klijentom
    PARENT_DOWN  = 102,  ///< T_io: pukla veza ka roditelju
    PARENT_UP    = 103,  ///< T_roditelj: nova veza ka roditelju, čeka REGISTER_ACK
    SHUTDOWN     = 104,  ///< poslednja poruka ulaznog reda pri gašenju
    ZATVORI      = 105,  ///< T_obrada -> T_send: odbaci neposlato i zatvori soket posle čišćenja stanja
    PREKINI      = 106   ///< T_obrada -> T_send: pošalji ono što je već u redu za vezu, pa je
                         ///< prekini (shutdown) dok je T_io još čita; npr. odbijen dupli ID
                         ///< (PODELA 5.1, tačka 3). Zatim stiže DISCONNECT, pa ZATVORI.
};

/// Kod razloga u POWER_RESP i REVOKE.
enum class Razlog : uint8_t {
    OK            = 0,
    BUDZET        = 1,  ///< ovaj deo mreže ne sme toliko da odobri
    ODOZGO        = 2,  ///< viši nivo nije odobrio
    ROK           = 3,  ///< istekao rok
    BEZ_RODITELJA = 4,  ///< veza ka roditelju ne postoji
    GASENJE       = 5   ///< čvor se gasi
};

/// Ko se registruje (polje tip_klijenta u REGISTER).
enum class Uloga : uint8_t {
    UREDJAJ   = 1,
    AGREGATOR = 2
};

/// Ishod registracije (polje status u REGISTER_ACK).
enum class StatusRegistracije : uint8_t {
    PRIHVACEN = 0,
    DUPLI_ID  = 1
};

/// Stanje veze ka roditelju (PODELA_RADA 5.1): posle PARENT_UP veza čeka REGISTER_ACK,
/// a aktivna je tek posle uspešnog ACK-a.
enum class StanjeRegistracije : uint8_t {
    NEPOVEZAN = 0,
    CEKA_ACK  = 1,
    AKTIVNA   = 2
};

/// Identitet veze: soket i lokalni redni broj uspostavljanja veze. Windows ponovo koristi
/// vrednosti soketa, pa broj razlikuje staru i novu vezu sa istim soketom.
struct IdVeze {
    SOCKET   soket;
    uint32_t broj;  ///< 0 = nema veze; dodeljuje se rastuće pri svakom accept() i connect()
};

/// Tela mrežnih poruka. Polja i redosled su kao u DIZAJN.md, odeljak Format poruka.
struct TeloRegister {
    Uloga    tip_klijenta;
    uint32_t id;
    SnagaW   budzet;  ///< B u W; 0 za uređaj
};

struct TeloRegisterAck {
    StatusRegistracije status;
    uint32_t           parent_id;  ///< Izvor ima id 0
};

struct TeloPowerReq {
    uint32_t req_id;
    SnagaW   snaga;
    uint32_t rok_ms;
};

struct TeloPowerResp {
    uint32_t req_id;
    uint8_t  odobreno;  ///< 1 = odobreno, 0 = odbijeno
    Razlog   razlog;
    SnagaW   snaga;     ///< odobren iznos; 0 ako je odbijeno
};

struct TeloRelease {
    uint32_t req_id;  ///< uređaj: req_id odobrenog zahteva; agregator: 0
    SnagaW   snaga;   ///< uređaj: ne koristi se; agregator: koliko vraća
};

struct TeloStatus {
    uint32_t id;
    uint32_t parent_id;
    SnagaW   B;
    SnagaW   H;
    SnagaW   U;
    SnagaW   R;
    SnagaW   W;
    uint16_t br_uredjaja;
    uint16_t br_dece;
};

struct TeloRevoke {
    Razlog razlog;
};

/// Jedna poruka u ulaznom ili izlaznom redu. Telo važi prema polju `tip`; interne poruke
/// nemaju telo. Polja veza, vreme_prijema_ms i trag su lokalna i nikad se ne šalju.
struct Poruka {
    TipPoruke tip;
    IdVeze    veza;              ///< sa koje veze je stigla (ulaz) ili na koju ide (izlaz)
    uint64_t  vreme_prijema_ms;  ///< GetTickCount64() kada je cela poruka primljena (K7)
    uint32_t  trag;              ///< lokalna oznaka za praćenje zahteva kroz nivoe (T2)
    union {
        TeloRegister    reg;
        TeloRegisterAck ack;
        TeloPowerReq    req;
        TeloPowerResp   resp;
        TeloRelease     rel;
        TeloStatus      status;
        TeloRevoke      revoke;
    } telo;
};

/// Vraća poruku zadatog tipa u kojoj su sva ostala polja 0, osim veza.soket,
/// koji je INVALID_SOCKET (veza.broj = 0 znači da poruka nije vezana ni za jednu vezu).
Poruka Poruka_Napravi(TipPoruke tip);

/// Da li je tip mrežna poruka (1–7). Interne i nepoznate poruke vraćaju false.
bool Poruka_JeMrezna(TipPoruke tip);

/// Ime tipa za ispis i logove, npr. "POWER_REQ". Za nepoznat tip vraća "?".
const char* Poruka_ImeTipa(TipPoruke tip);

/// Ime razloga za ispis, npr. "BEZ_RODITELJA". Za nepoznat kod vraća "?".
const char* Razlog_Ime(Razlog razlog);
