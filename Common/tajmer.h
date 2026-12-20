#pragma once
/**
 * @file tajmer.h
 * Nit T_tajmer (K9): na svakih `perioda_ms` stavlja TICK u ulazni red. Na TICK T_obrada odbija
 * zahteve kojima je istekao rok, oslobađa snagu posle karantina i jednom u sekundi pravi STATUS
 * (DIZAJN.md: Kratak opis, Niti i sinhronizacija). T_tajmer ne čita stanje, pa mu ne treba lock.
 *
 * Raspored ne kasni: k-ti TICK ide u trenutku pocetak + k · perioda_ms. Ako nit zakasni više od
 * jedne periode (npr. Red_Stavi je čekao na pun red), propušteni TICK-ovi se ne nadoknađuju
 * naletom, nego se sledeći zakazuje za prvi budući trenutak iz istog rasporeda.
 * Polje vreme_prijema_ms u TICK-u je GetTickCount64() kada je TICK napravljen, pre eventualnog
 * čekanja na pun red, pa je samo informativno. Rokove T_obrada proverava po sopstvenom
 * GetTickCount64() u trenutku obrade, jer i čekanje u redu traje.
 *
 * Gašenje (PODELA 5.5, korak 1): Tajmer_Zaustavi postavlja stop event i čeka nit. Nit koja čeka
 * u Red_Stavi na punom redu izlazi tek kada T_obrada uzme poruku ili se red zatvori; T_obrada u
 * koraku 1 još radi, pa se to uvek desi.
 */

#include "red.h"

struct Tajmer {
    Red*            ulaz;
    uint32_t        perioda_ms;
    HANDLE          nit;
    HANDLE          stop;     ///< event sa ručnim resetovanjem
    bool            pokrenut;
    volatile LONG64 poslato;  ///< TICK-ova uspešno stavljenih u red
    /// TICK-ova preskočenih zbog kašnjenja ili neuspelog upisa. GetTickCount64 napreduje u
    /// koracima od oko 16 ms, pa kod periode ispod oko 40 ms brojač povremeno prijavi propušten
    /// termin i bez stvarnog kašnjenja. Za periodu od 100 ms to se ne dešava.
    volatile LONG64 propusteno;
};

/// Pokreće T_tajmer. Prvi TICK ide posle jedne periode. Vraća false ako je `ulaz` nullptr,
/// `perioda_ms` 0 ili pravljenje eventa ili niti ne uspe; tada je Tajmer_Zaustavi bezbedan.
bool Tajmer_Pokreni(Tajmer* t, Red* ulaz, uint32_t perioda_ms);

/// Zaustavlja nit, čeka je i zatvara handle-ove. Bezbedno dvaput i posle neuspelog
/// Tajmer_Pokreni. Nit izlazi i sama kada je ulazni red zatvoren (Red_Stavi vrati false, a
/// Red_JeZatvoren true); ako upis ne uspe zbog memorije, TICK se računa kao propušten.
void Tajmer_Zaustavi(Tajmer* t);

/// Broj TICK-ova stavljenih u red.
uint64_t Tajmer_Poslato(Tajmer* t);
