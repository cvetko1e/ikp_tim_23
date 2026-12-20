#pragma once
/**
 * @file privremena_obrada.h
 * Pojednostavljena T_obrada (K9), samo za testove čvora (test_cvor.cpp), pa je u projektu Tests,
 * a ne u rešenju. Radi samo sa vezama, bez budžeta, pa se povezivanje, registracija, ponovno
 * povezivanje i gašenje (PODELA_RADA K9 i 5.1) proveravaju nezavisno od pravila budžeta.
 * Agregator koristi pravu obradu (obrada.h, A4 i A5).
 *
 * Šta radi:
 * - PARENT_UP: pamti vezu ka roditelju, stanje CEKA_ACK;
 * - REGISTER_ACK sa te veze: PRIHVACEN -> AKTIVNA; DUPLI_ID se samo ispiše;
 * - PARENT_DOWN: ZATVORI za tu vezu; ako je trenutna, stanje NEPOVEZAN i Roditelj_PonovoPovezi;
 * - REGISTER od deteta: REGISTER_ACK PRIHVACEN sa parent_id = ID ovog čvora (bez provere
 *   duplog ID-ja; to radi A4);
 * - DISCONNECT: ZATVORI za tu vezu;
 * - TICK i ostale mrežne poruke: samo se broje (POWER_REQ ostaje bez odgovora!);
 * - SHUTDOWN: zatvara izlazni red i izlazi.
 */

#include "cvor.h"

struct PrivremenaObrada {
    bool ispis;  ///< ispisivati promene veze ka roditelju i registracije dece

    // Menja samo T_obrada; ostale niti čitaju Interlocked.
    volatile LONG   stanje_roditelja;  ///< StanjeRegistracije
    volatile LONG64 roditelj_ack;      ///< primljenih REGISTER_ACK PRIHVACEN od roditelja
    volatile LONG64 roditelj_prekida;  ///< PARENT_DOWN za trenutnu vezu
    volatile LONG64 dece_registrovano; ///< poslatih REGISTER_ACK deci
    volatile LONG64 dece_prekida;      ///< DISCONNECT
    volatile LONG64 tickova;
    volatile LONG64 ostalih;           ///< mrežne poruke koje privremena obrada ne obrađuje
    IdVeze          roditelj;          ///< trenutna veza ka roditelju (samo T_obrada)
};

/// Prazno stanje (NEPOVEZAN, brojači 0).
void PrivremenaObrada_Inicijalizuj(PrivremenaObrada* o, bool ispis);

/// Funkcija niti T_obrada za CvorPodesavanja::obrada; stanje_obrade je PrivremenaObrada*.
unsigned __stdcall PrivremenaObrada_Petlja(void* okruzenje);

/// Trenutno stanje veze ka roditelju (čitanje iz druge niti).
StanjeRegistracije PrivremenaObrada_StanjeRoditelja(PrivremenaObrada* o);
