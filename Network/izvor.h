#pragma once
/**
 * @file izvor.h
 * Niti Izvora (A6): T_prijem i T_ispis. Pravila odobravanja su u Common/izvor_stanje.h.
 * Izvor: DIZAJN.md (Kratak opis, Prekid veze, Uredno gašenje) i PODELA_RADA (A6, 5.4 i 5.5).
 *
 * T_prijem sama radi sve sa mrežom: prihvata vezu, čita, odgovara, prati karantin i šalje odložene
 * odgovore. Čeka samo u select(), najviše Konst::SELECT_TIMEOUT_MS, a kraće ako pre toga treba
 * poslati odložen odgovor. Nijedno čekanje zato ne zadržava ostale poslove.
 *
 * Veze: pored korena se drži još najviše jedna veza, koja tek treba da se registruje. Tako drugi
 * agregator odmah dobija odbijenicu, a veza koja ništa ne pošalje ne može da zauzme mesto korenu:
 * prekida se posle IZVOR_REGISTRACIJA_MS.
 *
 * Kašnjenje odgovora (za test rokova): odluka se donosi odmah po prijemu zahteva i snaga je od tada
 * dodeljena, a samo se POWER_RESP šalje `kasnjenje_ms` kasnije. Tako koren može da dobije
 * odobrenje posle isteka roka, pa se proverava i vraćanje zakasnele snage.
 *
 * Spor koren: ako odgovori ne staju u izlazni bafer (Konst::TX_MAX_B) ili se on ne isprazni za
 * Konst::TX_SPOR_MS, veza se prekida.
 *
 * T_ispis periodično pravi tekst pod zaključavanjem, a ispisuje ga posle otključavanja, pa spora
 * konzola ne zadržava T_prijem.
 *
 * Gašenje: obe niti čekaju i na stop event. T_prijem ga proverava posle svakog select(), zatvara
 * slušajući soket i veze i izlazi. Koren to vidi kao prekid veze ka roditelju.
 */

#include "izvor_stanje.h"
#include "kruzni_bafer.h"
#include "lista.h"
#include "soketi.h"

constexpr uint32_t IZVOR_ISPIS_MS        = 1000;  ///< perioda ispisa; toliko često stiže i STATUS
constexpr uint32_t IZVOR_REGISTRACIJA_MS = 2000;  ///< koliko nova veza ima vremena za REGISTER
constexpr uint32_t IZVOR_VEZA            = 2;     ///< koren i jedna veza koja čeka registraciju

/// Prima gotov tekst prikaza. Poziva se iz niti T_ispis, bez zaključavanja.
typedef void (*IzvorIspis)(const char* tekst, void* kontekst);

struct IzvorPodesavanja {
    uint16_t   port;          ///< port na kom Izvor sluša; 0 = bira sistem (testovi)
    SnagaW     ukupno;        ///< snaga koju Izvor može da odobri korenu
    uint32_t   kasnjenje_ms;  ///< za koliko se odlaže svaki POWER_RESP; 0 = bez odlaganja
    uint32_t   ispis_ms;      ///< perioda ispisa (u programu IZVOR_ISPIS_MS)
    IzvorIspis ispisi;
    void*      kontekst;      ///< argument za `ispisi`
};

/// Jedna veza T_prijem niti. Baferi se alociraju jednom, pri pokretanju.
struct IzvorVeza {
    SOCKET      soket;     ///< INVALID_SOCKET = slobodno mesto
    bool        koren;     ///< veza je registrovana
    uint64_t    od_ms;     ///< kada je prihvaćena
    uint64_t    tx_od_ms;  ///< od kada u izlaznom baferu ima neposlatih bajtova
    KruzniBafer rx;
    KruzniBafer tx;
};

/// Izvor u radu. Polja su unutrašnja; spolja se čitaju samo `port` i, posle gašenja, `brojaci`.
struct Izvor {
    IzvorPodesavanja pod;
    uint16_t         port;      ///< stvarni port na kom sluša
    IzvorBrojaci     brojaci;   ///< konačne vrednosti, upisuje ih Izvor_Zaustavi
    CRITICAL_SECTION cs;        ///< štiti `stanje`, koje dele T_prijem i T_ispis
    bool             cs_ok;     ///< cs je inicijalizovan
    IzvorStanje      stanje;
    SOCKET           slusa;     ///< od ovog polja do `odlozeni` koristi samo T_prijem
    IzvorVeza        veze[IZVOR_VEZA];
    Lista            odlozeni;  ///< odgovori korenu koji čekaju trenutak slanja
    HANDLE           stop;      ///< event sa ručnim resetovanjem
    HANDLE           nit_prijem;
    HANDLE           nit_ispis;
};

/// Počinje da sluša i pokreće obe niti. WinSock mora već biti pokrenut (Soket_Pokreni). Pri grešci
/// upisuje opis u `greska`, oslobađa sve što je zauzeto i vraća false.
bool Izvor_Pokreni(Izvor* iz, const IzvorPodesavanja* pod, char* greska, size_t kap_greske);

/// Uredno gašenje: signalizira stop, čeka obe niti, pa zatvara sokete i handle-ove i oslobađa
/// memoriju. Bezbedno je dvaput i posle neuspelog Izvor_Pokreni.
void Izvor_Zaustavi(Izvor* iz);
