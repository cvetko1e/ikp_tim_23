#pragma once
/**
 * @file konfig.h
 * Argumenti komandne linije za tri programa (K2). Snaga se na ulazu zadaje u kW
 * (do tri decimale), a čuva u vatima. ID-jevi moraju biti u opsezima iz konstante.h.
 *
 *   Agregator.exe --id N --port P --budzet KW --roditelj IP:PORT [--prag-viska PROCENAT]
 *                 [--trag PUTANJA] [--trag-najvise N]
 *   Izvor.exe     --port P --ukupno KW [--kasnjenje-ms N]
 *   Potrosac.exe  --agregator IP:PORT [--agregator2 IP:PORT] --prvi-id N [--uredjaja N]
 *                 [--zahteva N] [--snaga KWmin-KWmax] [--zadrzavanje-ms N] [--rok-ms N]
 *                 [--spor] [--spor-ms N] [--krugova N] [--pauza] [--csv PUTANJA]
 */

#include <stddef.h>
#include <stdint.h>

#include "tipovi.h"

struct AdresaIpPort {
    char     ip[16];  ///< IPv4 u tačkastom zapisu, npr. "127.0.0.1"
    uint16_t port;
};

struct KonfigAgregatora {
    uint32_t     id;
    uint16_t     port;                 ///< port na kom sluša decu
    SnagaW       budzet;               ///< B
    AdresaIpPort roditelj;             ///< nadređeni agregator ili Izvor
    uint32_t     prag_viska_procenat;  ///< 0–100; 0 = odmah vraća sav višak (stress test 2)
    char         trag[260];            ///< CSV traga zahteva za T2 (A4); prazno = bez traga
    uint32_t     trag_najvise;         ///< koliko zahteva trag pamti (samo uz trag)
};

struct KonfigIzvora {
    uint16_t port;
    SnagaW   ukupno;        ///< ukupna snaga koju Izvor može da odobri korenu
    uint32_t kasnjenje_ms;  ///< veštačko kašnjenje odgovora za test rokova (0 = bez)
};

struct KonfigPotrosaca {
    AdresaIpPort agregator;
    AdresaIpPort agregator2;           ///< druga grana (T1); važi samo uz ima_agregator2
    bool         ima_agregator2;       ///< prva polovina uređaja ide na agregator, ostali na agregator2
    uint32_t     broj_uredjaja;        ///< broj niti T_uredjaj
    uint32_t     prvi_id;              ///< ID prvog uređaja; ostali su uzastopni
    uint32_t     zahteva_po_uredjaju;
    SnagaW       snaga_min;
    SnagaW       snaga_max;
    uint32_t     zadrzavanje_ms;       ///< koliko uređaj drži odobrenu snagu pre RELEASE
    uint32_t     rok_ms;               ///< rok_ms u POWER_REQ
    bool         spor_klijent;         ///< režim u kom simulator prestaje da čita odgovore
    uint32_t     spor_ms;              ///< koliko spor klijent ne čita (podrazumevano 10.000)
    uint32_t     krugova;              ///< koliko puta se ceo test ponavlja u istom procesu (T3)
    bool         pauza;                ///< posle svakog kruga čeka Enter (snimak UMDH, T3)
    char         csv[260];             ///< putanja CSV izveštaja; prazno = bez CSV-a
};

/// Parsira argumente Agregatora. Pri grešci vraća false i upisuje poruku u `greska`.
bool Konfig_Agregator(int argc, char** argv, KonfigAgregatora* k, char* greska, size_t kap_greske);

/// Parsira argumente Izvora. Pri grešci vraća false i upisuje poruku u `greska`.
bool Konfig_Izvor(int argc, char** argv, KonfigIzvora* k, char* greska, size_t kap_greske);

/// Parsira argumente Potrošača. Pri grešci vraća false i upisuje poruku u `greska`.
bool Konfig_Potrosac(int argc, char** argv, KonfigPotrosaca* k, char* greska, size_t kap_greske);

/// Uputstvo za upotrebu programa ("Agregator", "Izvor" ili "Potrosac").
const char* Konfig_Uputstvo(const char* program);

/// "50" -> 50000 W, "1.5" -> 1500 W, "0.001" -> 1 W. Najviše tri decimale, rezultat > 0
/// i staje u uint32_t. Vraća false za neispravan zapis.
bool Konfig_ParsirajKw(const char* tekst, SnagaW* vati);

/// "127.0.0.1:5000" -> ip i port (1–65535). Vraća false za neispravan zapis.
bool Konfig_ParsirajAdresu(const char* tekst, AdresaIpPort* adresa);

/// Ceo dekadni broj u opsegu [min, max]. Vraća false za neispravan zapis ili broj van opsega.
bool Konfig_ParsirajBroj(const char* tekst, uint32_t min, uint32_t max, uint32_t* broj);
