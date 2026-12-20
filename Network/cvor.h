#pragma once
/**
 * @file cvor.h
 * Životni ciklus Agregatora (K9): pokretanje svih niti i uredno gašenje po PODELA_RADA 5.5.
 * Glavna nit (Agregator/main.cpp) samo učita konfiguraciju, pozove Cvor_Pokreni, čeka q ili
 * Ctrl+C i pozove Cvor_Zaustavi. Izvor: DIZAJN.md (Niti i sinhronizacija, Uredno gašenje).
 *
 * Niti jednog čvora: T_accept i T_io × k (Mreza, K7), T_send (Slanje, K8), T_roditelj i
 * T_tajmer (K9) i T_obrada. T_obrada je Aleksin deo (A4, A5): čvor je pokreće kao funkciju niti
 * iz CvorPodesavanja i daje joj ObradaOkruzenje. Agregator koristi pravu obradu (obrada.h), a
 * testovi čvora pojednostavljenu, samo sa vezama (Tests/privremena_obrada.h).
 *
 * Ugovor za funkciju T_obrada:
 * - uzima događaje iz `ulaz` (Red_Uzmi) dok ne dobije SHUTDOWN, koji je uvek poslednji;
 * - odgovore, upite, STATUS, REVOKE, ZATVORI i PREKINI stavlja u `izlaz`;
 * - za svaki DISCONNECT i PARENT_DOWN stavi tačno jedan ZATVORI za tu vezu, a posle
 *   PARENT_DOWN pozove Roditelj_PonovoPovezi(roditelj, &p.veza). Prava obrada (A5) to radi
 *   tek 2 s posle PARENT_DOWN (KARANTIN, DIZAJN „Prekid veze“), pa T_roditelj sam ne čeka:
 *   na poziv odmah pokušava, a posle neuspeha svake 1 s. Obrada iz testova ga poziva odmah;
 * - posle SHUTDOWN-a zatvori `izlaz` (Red_Zatvori) i vrati se (korak 3).
 *
 * Gašenje, Cvor_Zaustavi (PODELA 5.5):
 * 1. zaustavlja T_accept (zatvara slušajući soket), T_roditelj i T_tajmer i čeka ih;
 * 2. Red_ZavrsiUlaz: SHUTDOWN je poslednji događaj, a T_io posle toga zadržava svoje sokete;
 * 3. čeka da T_obrada obradi ostatak i izađe;
 * 4. Slanje_Zaustavi: T_send šalje ostatak najviše 1 s; zatim Mreza_ZaustaviIo: T_io zatvara
 *    sokete koje još drži;
 * 5. Mreza_Oslobodi zatvara sokete zaostale u redovima novih veza; oslobađaju se redovi i
 *    handle-ovi. WSACleanup poziva glavna nit posle Cvor_Zaustavi.
 */

#include "konfig.h"
#include "mreza.h"
#include "roditelj.h"
#include "slanje.h"
#include "tajmer.h"

#include <stddef.h>

/// Šta nit T_obrada dobija od čvora (argument funkcije niti).
struct ObradaOkruzenje {
    Red*      ulaz;      ///< svi događaji; poslednji je SHUTDOWN
    Red*      izlaz;     ///< sve što T_send šalje ili zatvara; T_obrada ga zatvara posle SHUTDOWN-a
    Roditelj* roditelj;  ///< Roditelj_PonovoPovezi posle PARENT_DOWN
    uint32_t  id;        ///< ID ovog čvora
    SnagaW    budzet;    ///< B ovog čvora
    void*     stanje;    ///< CvorPodesavanja::stanje_obrade (npr. stanje budžeta iz A4)
};

/// Funkcija niti T_obrada; argument je ObradaOkruzenje*.
typedef unsigned(__stdcall* NitObrade)(void* okruzenje);

struct CvorPodesavanja {
    uint32_t     id;
    SnagaW       budzet;
    uint16_t     port;          ///< port za decu; 0 = bilo koji slobodan (testovi)
    AdresaIpPort roditelj;
    NitObrade    obrada;        ///< funkcija niti T_obrada
    void*        stanje_obrade;
    uint32_t     tick_ms;       ///< perioda T_tajmer-a (Konst::TICK_MS)
    uint32_t     pauza_ms;      ///< pauza između pokušaja povezivanja (Konst::POVEZIVANJE_PAUZA_MS)
    uint32_t     connect_ms;    ///< najduže čekanje jednog connect-a ka roditelju
    uint32_t     gasenje_slanja_ms;  ///< rok T_send-a pri gašenju (Konst::GASENJE_SLANJE_MS)
};

/// Delovi čvora; polja su unutrašnja, a T_obrada vidi samo ObradaOkruzenje.
struct Cvor {
    Red             ulaz;
    Red             izlaz;
    Mreza           mreza;
    Slanje          slanje;
    Roditelj        roditelj;
    Tajmer          tajmer;
    ObradaOkruzenje okruzenje;
    HANDLE          nit_obrade;
    uint16_t        port;       ///< stvarni port na kom čvor sluša
    bool            ulaz_ok;
    bool            izlaz_ok;
    bool            pokrenut;   ///< Cvor_Pokreni je počeo; Cvor_Zaustavi ima šta da radi
};

/// Podrazumevana podešavanja bez ID-ja, budžeta, adrese roditelja i obrade: port 0 i vremena
/// iz konstante.h (connect_ms 1000).
CvorPodesavanja Cvor_Podrazumevano();

/// Pokreće sve niti čvora redom: redovi, slušanje i T_accept, T_send, T_obrada, T_tajmer i
/// T_roditelj. Pri grešci upisuje opis u `greska`, gasi ono što je već pokrenuto i vraća false;
/// tada je Cvor_Zaustavi bezbedan.
bool Cvor_Pokreni(Cvor* c, const CvorPodesavanja* pod, char* greska, size_t kap_greske);

/// Uredno gašenje (koraci 1–5 iz opisa iznad). Bezbedno dvaput i posle neuspelog Cvor_Pokreni.
void Cvor_Zaustavi(Cvor* c);
