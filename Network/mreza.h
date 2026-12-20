#pragma once
/**
 * @file mreza.h
 * Prijem na agregatoru (K7): nit T_accept prihvata veze, a niti T_io × k čitaju sokete preko
 * select() i cele poruke stavljaju u ulazni red. Izvor: DIZAJN.md (Kratak opis, Niti i
 * sinhronizacija, Prekid veze, Uredno gašenje) i PODELA_RADA (K7, 5.1, 5.3, 5.4 i 5.5).
 *
 * Tok jedne veze:
 * 1. T_accept (ili T_roditelj iz K9) dobije soket. Mreza_NoviId mu dodeli IdVeze, a
 *    Mreza_PredajVezu ga stavi u red novih veza jedne T_io niti i probudi je.
 *    T_roditelj između ta dva poziva stavlja REGISTER u izlazni red (PODELA 5.1, tačka 1).
 * 2. T_io preuzme vezu. Za vezu ka roditelju prvo stavi PARENT_UP u ulazni red, a tek onda
 *    počne da čita, pa PARENT_UP uvek prethodi prvoj poruci sa te veze.
 * 3. T_io slaže bajtove veze u njen kružni bafer. Svaku celu poruku (Protokol_Izvuci) stavlja
 *    u ulazni red sa veza = IdVeze i vreme_prijema_ms = GetTickCount64() u trenutku kada je
 *    poruka postala cela (PODELA 5.3).
 * 4. Kada recv() vrati 0 ili grešku, ili stigne neispravan format, T_io izbaci soket iz svog
 *    skupa i stavi DISCONNECT (za roditelja PARENT_DOWN) sa istim IdVeze. Soket NE zatvara:
 *    zatvara ga T_send na ZATVORI, posle čišćenja stanja u T_obrada (DIZAJN, Ko zatvara soket).
 *    Isto važi kada vezu prekine T_send (spor klijent ili PREKINI): shutdown() pa
 *    Mreza_ProbudiIo, posle čega recv() vrati grešku.
 *
 * T_io niti nastaju po potrebi: nova veza ide prvoj niti koja ima manje od 63 veze, a kada
 * su sve pune, pokreće se nova (najviše Konst::MAX_TIO_NITI). Tako je k = ⌈broj veza / 63⌉.
 *
 * Gašenje (PODELA 5.5):
 * - korak 1: Mreza_ZaustaviPrijem zaustavlja T_accept i zatvara slušajući soket;
 * - korak 2: kada se ulazni red zatvori (Red_ZavrsiUlaz), T_io to primeti pri sledećem
 *   buđenju ili odbijenom događaju i prestaje da čita. Sve veze koje drži ostaju njene, a
 *   aktivne sokete ne zatvara;
 * - korak 4: Mreza_ZaustaviIo (posle izlaska T_send) budi svaku T_io. Ona zatvara preostale
 *   sokete iz svog skupa i izlazi;
 * - korak 5: Mreza_Oslobodi zatvara sokete zaostale u redovima novih veza i oslobađa sve.
 */

#include "kruzni_bafer.h"
#include "konstante.h"
#include "red.h"
#include "red_soketa.h"
#include "soketi.h"

struct Mreza;

/// Jedna veza koju čita T_io. Koristi je samo ta T_io nit.
struct VezaIo {
    IdVeze      id;
    bool        roditelj;  ///< veza ka roditelju: PARENT_UP i PARENT_DOWN umesto DISCONNECT
    bool        proveri;   ///< tek preuzeta: probati recv() odmah, bez čekanja na select()
    KruzniBafer rx;        ///< bajtovi koji još ne čine celu poruku
};

/// Jedna T_io nit sa svojim soketom za buđenje i redom novih veza.
struct NitIo {
    Mreza*        mreza;
    HANDLE        nit;
    Budjenje      budjenje;
    RedSoketa     nove;
    volatile LONG zauzeto;  ///< aktivne veze + predate a još nepreuzete (≤ MAX_VEZA_PO_TIO)
    volatile LONG citaj_sve;  ///< Mreza_ProbudiIo: u sledećem prolazu probati recv() na svim vezama

    // Sledeća polja menja samo T_io nit.
    VezaIo        veze[Konst::MAX_VEZA_PO_TIO];
    uint32_t      broj_veza;
    volatile LONG ulaz_zatvoren;  ///< ulazni red je zatvoren; nit samo čeka zaustavljanje
};

/// Stanje prijema jednog agregatora. Polja su unutrašnja; koristiti funkcije ispod.
struct Mreza {
    Red*             ulaz;
    SOCKET           slusa;          ///< INVALID_SOCKET ako nema T_accept
    HANDLE           nit_accept;
    Budjenje         budjenje_accept;
    volatile LONG    stop_prijem;
    volatile LONG    stop_io;
    volatile LONG    sledeci_broj;   ///< poslednji dodeljen IdVeze.broj
    CRITICAL_SECTION cs;             ///< niti[], broj_niti i zaustavljeno
    NitIo*           niti[Konst::MAX_TIO_NITI];
    uint32_t         broj_niti;
    bool             zaustavljeno;   ///< posle Mreza_ZaustaviIo nove veze se odbijaju
    bool             pokrenuta;

    // Brojači za ispis i testove (Interlocked).
    volatile LONG64 prihvaceno;      ///< accept() je vratio vezu
    volatile LONG64 odbijeno;        ///< veza nije predata ni jednoj T_io (sve pune ili gašenje)
    volatile LONG64 primljeno;       ///< celih poruka stavljeno u ulazni red
    volatile LONG64 prekida;         ///< DISCONNECT i PARENT_DOWN stavljeni u ulazni red
    volatile LONG64 gresaka_formata; ///< veze prekinute zbog neispravne poruke
    volatile LONG64 nema_memorije;   ///< Red_Stavi nije uspeo da proširi red; događaj je ponovljen
};

/// Vrednosti brojača. Svaki brojač se čita atomski, ali zajedno nisu presek iz istog
/// trenutka: niti ih menjaju i dok se čitaju.
struct MrezaBrojaci {
    uint32_t niti_io;
    uint32_t aktivnih_veza;  ///< zbir NitIo::zauzeto
    uint64_t prihvaceno;
    uint64_t odbijeno;
    uint64_t primljeno;
    uint64_t prekida;
    uint64_t gresaka_formata;
    uint64_t nema_memorije;
    uint32_t niti_bez_ulaza;  ///< T_io niti koje su videle zatvoren ulazni red
};

/// Pokreće prijem. Cele poruke idu u `ulaz` (red mora živeti dok se ne pozove Mreza_Oslobodi).
/// Ako je `slusa` važeći slušajući soket (Soket_Slusaj), pokreće T_accept i preuzima soket:
/// zatvara ga Mreza_ZaustaviPrijem. Sa INVALID_SOCKET veze se dodaju samo sa
/// Mreza_PredajVezu. T_io niti nastaju tek sa prvom vezom.
/// Pri neuspehu vraća false; `slusa` tada ostaje pozivaocu, a Mreza_Oslobodi je bezbedan.
bool Mreza_Pokreni(Mreza* m, Red* ulaz, SOCKET slusa);

/// Dodeljuje novoj vezi identitet: soket i rastući lokalni broj (prvi je 1).
IdVeze Mreza_NoviId(Mreza* m, SOCKET s);

/// Predaje podešen soket (Soket_PodesiVezu) jednoj T_io niti i budi je. Vraća false ako su
/// sve niti pune, ako je prijem zaustavljen ili ako nova nit ne može da se pokrene; soket
/// tada ostaje pozivaocu.
/// Pozivalac koji još nije objavio ništa za tu vezu (T_accept) zatvara soket sam. Pozivalac
/// koji je već stavio poruku za nju u izlazni red (T_roditelj i REGISTER) ne zatvara soket
/// sam, nego stavlja ZATVORI u izlazni red, da bi ga T_send zatvorio posle te poruke i da
/// Windows ne bi isti handle dodelio novoj vezi pre nego što T_send završi sa starom.
bool Mreza_PredajVezu(Mreza* m, const IdVeze* id, bool roditelj);

/// Traži od svih T_io niti da u sledećem prolazu pokušaju recv() na svakoj svojoj vezi, a ne
/// samo na onima koje je select() označio, i budi ih. T_send ovo poziva posle shutdown() spore
/// ili prekinute veze: lokalni shutdown() ne budi select() u drugoj niti, a recv() posle njega
/// vraća WSAESHUTDOWN, pa T_io odmah prijavi DISCONNECT (ili PARENT_DOWN). Zahtev se pamti u
/// zastavici, pa važi i ako UDP buđenje ne uspe (tada najkasnije posle SELECT_TIMEOUT_MS).
/// Bezbedno iz bilo koje niti između Mreza_Pokreni i Mreza_Oslobodi, i nad nuliranom
/// strukturom pre Mreza_Pokreni. Mreza_Oslobodi se sme pozvati tek kada niko više ne poziva
/// ovu funkciju (na agregatoru: posle Slanje_Zaustavi).
void Mreza_ProbudiIo(Mreza* m);

/// Mreza_ProbudiIo sa potpisom povratnog poziva za Slanje_Pokreni (kontekst je Mreza*).
void Mreza_ProbudiIoPovratno(void* mreza);

/// Korak 1 gašenja: zaustavlja T_accept, čeka je i zatvara slušajući soket. Bezbedno dvaput.
void Mreza_ZaustaviPrijem(Mreza* m);

/// Korak 4 gašenja: odbija nove veze, budi svaku T_io i čeka je. T_io zatvara sokete koji su
/// ostali u njenom skupu. Soketi već prijavljeni sa DISCONNECT ili PARENT_DOWN pripadaju
/// T_send-u. Bezbedno dvaput.
/// Ulazni red treba da je već zatvoren (korak 2, Red_ZavrsiUlaz). Ako nije, a postoji bar
/// jedna T_io, ova funkcija ga zatvara sa Red_Zatvori, jer T_io koja čeka na punom redu u
/// Red_Stavi inače ne bi mogla da izađe; tada u redu nema završnog SHUTDOWN-a.
void Mreza_ZaustaviIo(Mreza* m);

/// Korak 5 gašenja: zaustavlja šta još radi, zatvara sokete zaostale u redovima novih veza i
/// oslobađa sve. Posle ovoga `m` se može ponovo pokrenuti. Bezbedno i posle neuspelog
/// Mreza_Pokreni.
void Mreza_Oslobodi(Mreza* m);

/// Popunjava `b` trenutnim vrednostima brojača.
void Mreza_Brojaci(Mreza* m, MrezaBrojaci* b);
