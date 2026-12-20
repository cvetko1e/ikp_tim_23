#pragma once
/**
 * @file izvestaj.h
 * Izveštaj Potrošača posle merenja (K10): zbir brojača svih uređaja, raspodela kašnjenja
 * (p50, p95, p99, max), provera da svaki poslat zahtev ima tačno jedan konačan ishod, ispis na
 * konzolu i CSV sa jednim redom po zahtevu (PODELA_RADA T1 i T2).
 *
 * Funkcije se zovu iz glavne niti, tek kada su sve niti uređaja završene, pa nema zaključavanja.
 */

#include "statistika.h"
#include "uredjaj.h"

#include <stdio.h>

/// Zbir jednog kruga merenja.
struct ZbirPotrosaca {
    uint32_t           uredjaja;       ///< n iz Izvestaj_Saberi
    uint32_t           registrovanih;  ///< uređaja sa bar jednom uspešnom registracijom
    StatistikaUredjaja ukupno;         ///< zbir svih brojača (i odbijeno_po_razlogu po indeksu)
    Raspodela          odgovori;       ///< kasnjenje_us za ODOBREN i ODBIJEN zajedno
    Raspodela          odobreni;       ///< kasnjenje_us samo za ODOBREN
    Raspodela          odbijeni;       ///< kasnjenje_us samo za ODBIJEN
    uint32_t           zapisa;         ///< poslatih zahteva prema zapisima (req_id != 0)
    uint32_t           ishod[6];       ///< broj zapisa po IshodZahteva, za poslate i neposlate
    uint32_t           neslaganja;     ///< provere koje nisu prošle (vidi Izvestaj_Saberi)
};

/// Sabira brojače svih uređaja i računa raspodele iz zapisa. Proverava i doslednost:
///  - svaki poslat zapis (req_id != 0) ima req_id = indeks + 1 i ishod ODOBREN, ODBIJEN,
///    IZGUBLJEN ili PREKINUT (CEKA posle kraja niti je greška);
///  - za svaki uređaj broj zapisa po ishodu jednak je brojačima odobreno, odbijeno, izgubljeno i
///    prekinuto, a broj poslatih zapisa brojaču poslato;
///  - neposlat zapis ima req_id 0 i ishod NEPOSLAT, a njihov broj je brojač neposlato.
/// Svaka neispunjena provera povećava `neslaganja` za 1 (najviše jednom po zapisu ili brojaču).
/// Za raspodele privremeno zauzima nizove (malloc) i oslobađa ih pre povratka.
/// Vraća false ako nema memorije; tada `*z` sadrži samo brojače, a raspodele su nule.
/// n = 0 daje prazan zbir i vraća true.
bool Izvestaj_Saberi(const Uredjaj* uredjaji, uint32_t n, ZbirPotrosaca* z);

/// Ispisuje zbir čitljivo (kašnjenja u ms sa tri decimale, npr. "p95 = 1.234 ms"):
/// uređaji i registracije, poslato, odobreno, odbijeno po razlogu (Razlog_Ime), izgubljeno,
/// zakasnelo, duplikati, nepoznati odgovori, prekinuto, neposlato, REVOKE i opozvano, prekidi
/// veze, neuspela povezivanja, odbijene registracije, neočekivane poruke i greške protokola,
/// raspodele (broj, min, p50, p95, p99, max, prosek), trajanje i broj odgovora u sekundi.
/// Poslednji red je provera za T1:
///   "Provera: odobreno + odbijeno = poslato (X + Y = Z), registrovano R od N, neposlato 0,
///    izgubljenih 0, duplikata 0: DA"
/// (u jednom redu) ili ": NE" kada Izvestaj_Prolazi vraća false; uz neslaganja > 0 dopisuje i
/// njihov broj.
void Izvestaj_Ispisi(FILE* f, const ZbirPotrosaca* z, uint64_t trajanje_ms);

/// Da li je krug prošao proveru za T1. Test se računa kao urađen tek kada se svaki uređaj
/// registrovao i poslao sve zahteve, pa krug bez agregatora (0 poslatih) ne prolazi. Uslovi:
/// bar jedan uređaj, svi registrovani, neposlato = 0, odobreno + odbijeno = poslato,
/// izgubljeno = 0, duplikata = 0 i neslaganja = 0.
bool Izvestaj_Prolazi(const ZbirPotrosaca* z);

/// Upisuje CSV sa jednim redom po poslatom zahtevu (req_id != 0), redom uređaja pa req_id:
///   krug,uredjaj,req_id,snaga_w,ishod,razlog,poslat_ms,odgovor_ms,kraj_ms,kasnjenje_us,zakasneo,opozvan
/// ishod je Ishod_Ime, razlog Razlog_Ime, zakasneo i opozvan su 0 ili 1. Kada je `dopisi` false,
/// pravi nov fajl i upisuje zaglavlje; kada je true, dopisuje redove na kraj postojećeg fajla
/// bez zaglavlja (sledeći krug istog pokretanja). Vraća false ako fajl ne može da se otvori ili
/// upis ne uspe.
bool Izvestaj_UpisiCsv(const char* putanja, uint32_t krug, const Uredjaj* uredjaji, uint32_t n,
                       bool dopisi);
