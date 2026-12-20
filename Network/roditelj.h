#pragma once
/**
 * @file roditelj.h
 * Nit T_roditelj (K9): otvara vezu ka roditelju (nadređeni agregator ili Izvor) pri startu i
 * ponovo posle svakog prekida. Izvor: DIZAJN.md (Prekid veze, Ponovno povezivanje) i
 * PODELA_RADA (K9, 5.1, 5.4 i 5.5).
 *
 * Jedan pokušaj (PODELA 5.1, tačka 1):
 * 1. Soket_Povezi na adresu roditelja, čeka najviše connect_ms. Ako ne uspe, čeka pauza_ms
 *    (1 s) i pokušava ponovo, dok ne uspe ili dok se ne zaustavi.
 * 2. Mreza_NoviId dodeli vezi IdVeze, a nit ga zapamti kao trenutnu vezu (Roditelj_PonovoPovezi).
 * 3. REGISTER (uloga AGREGATOR, id i budžet čvora, veza = IdVeze) ide u izlazni red.
 * 4. Mreza_PredajVezu(..., roditelj = true) preda soket T_io. T_io stavlja PARENT_UP u ulazni
 *    red pre prve poruke sa te veze, pa T_obrada uvek prvo vidi PARENT_UP, a roditelj prvo REGISTER.
 *    Ako predaja ne uspe, nit ne zatvara soket sama, jer je REGISTER već u izlaznom redu: stavlja
 *    ZATVORI za tu vezu (zatvara ga T_send) i posle pauza_ms pokušava ponovo.
 * 5. Nit čeka da T_obrada pozove Roditelj_PonovoPovezi za tu vezu (posle PARENT_DOWN) ili
 *    da se nit zaustavi. Između početaka dva pokušaja mora proći najmanje pauza_ms (1 s po
 *    PODELA 5.1), pa na poziv čeka samo preostalo vreme pre povratka na korak 1.
 *
 * Ako izlazni red odbije REGISTER, ništa za tu vezu nije objavljeno, pa nit sama zatvara soket.
 * Ako je red zatvoren (gašenje ili T_obrada više ne radi), nit izlazi; inače (nema memorije)
 * čeka pauza_ms i pokušava ponovo. ZATVORI posle neuspele predaje se ponavlja dok red ne primi
 * poruku (nedostatak memorije) ili dok se red ne zatvori. Zatvoren red znači da T_obrada više
 * ne radi (u redovnom gašenju T_roditelj staje pre toga, u koraku 1): nit tada sama zatvara
 * soket i izlazi.
 *
 * Gašenje (PODELA 5.5, korak 1): Roditelj_Zaustavi postavlja stop event i čeka nit. Čekanje
 * pauze, razmaka i poziva Roditelj_PonovoPovezi prekida se odmah. Pokrenuti connect traje
 * najviše connect_ms. Veza predata T_io ostaje T_io i T_send-u.
 */

#include "konfig.h"
#include "mreza.h"

struct RoditeljPodesavanja {
    AdresaIpPort adresa;      ///< roditelj: agregator ili Izvor
    uint32_t     id;          ///< ID ovog čvora (u REGISTER)
    SnagaW       budzet;      ///< B ovog čvora (u REGISTER)
    uint32_t     pauza_ms;    ///< najmanji razmak između početaka pokušaja i pauza posle neuspeha
    uint32_t     connect_ms;  ///< najduže čekanje jednog connect-a
};

struct Roditelj {
    RoditeljPodesavanja pod;
    Mreza*              mreza;
    Red*                izlaz;
    HANDLE              nit;
    HANDLE              stop;     ///< event sa ručnim resetovanjem
    HANDLE              ponovo;   ///< event sa ručnim resetovanjem; postavlja Roditelj_PonovoPovezi
    bool                pokrenut;
    SRWLOCK             zakljucavanje;  ///< trenutna, ponovo (ResetEvent, SetEvent, CloseHandle)
    IdVeze              trenutna;  ///< veza koja čeka Roditelj_PonovoPovezi; broj 0 = nema

    // Brojači (Interlocked).
    volatile LONG64 pokusaja;          ///< pozivi Soket_Povezi
    volatile LONG64 povezivanja;       ///< veze predate T_io
    volatile LONG64 neuspelih_predaja; ///< REGISTER objavljen, a Mreza_PredajVezu nije uspela
};

/// Podrazumevana podešavanja bez adrese, ID-ja i budžeta: pauza Konst::POVEZIVANJE_PAUZA_MS,
/// connect_ms 1000.
RoditeljPodesavanja Roditelj_Podrazumevano();

/// Pokreće T_roditelj. `mreza` mora biti pokrenuta (Mreza_Pokreni), a `izlaz` je izlazni red
/// koji čita T_send. Vraća false pri neispravnim argumentima (nullptr, pauza_ms ili connect_ms 0,
/// id 0 ili budžet 0) ili grešci; tada je Roditelj_Zaustavi bezbedan.
bool Roditelj_Pokreni(Roditelj* r, Mreza* mreza, Red* izlaz, const RoditeljPodesavanja* pod);

/// Poziva T_obrada posle obrade PARENT_DOWN (i ZATVORI za tu vezu). T_obrada bira kada će
/// zatražiti novu vezu (A5 čeka 2 s), a T_roditelj poštuje razmak iz koraka 5.
/// `stara` je IdVeze iz PARENT_DOWN. Poziv za vezu koja nije trenutna (poređenje soketa i
/// broja, npr. zakasneli PARENT_DOWN starije veze ili veza čija predaja nije uspela) nema
/// efekta, pa ne može da otvori drugu vezu ka roditelju dok prva radi. Bezbedno iz bilo koje
/// niti, i nad nuliranom strukturom pre Roditelj_Pokreni.
void Roditelj_PonovoPovezi(Roditelj* r, const IdVeze* stara);

/// Korak 1 gašenja: zaustavlja nit, čeka je i zatvara handle-ove. Bezbedno dvaput i posle
/// neuspelog Roditelj_Pokreni.
void Roditelj_Zaustavi(Roditelj* r);
