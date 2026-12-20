/**
 * @file izvestaj.cpp
 * Provera zapisa, zbirni izveštaj Potrošača i izvoz zahteva u CSV (K10).
 */

#include "platforma.h"
#include "izvestaj.h"

#include <stdlib.h>
#include <string.h>

namespace {

/// Dodaje sve brojače jednog uređaja zbiru tekućeg kruga.
void DodajBrojace(StatistikaUredjaja* zbir, const StatistikaUredjaja& s)
{
    zbir->poslato += s.poslato;
    zbir->odobreno += s.odobreno;
    zbir->odbijeno += s.odbijeno;
    for (uint32_t i = 0; i < _countof(s.odbijeno_po_razlogu); ++i) {
        zbir->odbijeno_po_razlogu[i] += s.odbijeno_po_razlogu[i];
    }
    zbir->izgubljeno += s.izgubljeno;
    zbir->prekinuto += s.prekinuto;
    zbir->neposlato += s.neposlato;
    zbir->zakasnelo += s.zakasnelo;
    zbir->duplikata += s.duplikata;
    zbir->nepoznatih += s.nepoznatih;
    zbir->revoke += s.revoke;
    zbir->opozvano += s.opozvano;
    zbir->release += s.release;
    zbir->neocekivanih += s.neocekivanih;
    zbir->gresaka_protokola += s.gresaka_protokola;
    zbir->registracija += s.registracija;
    zbir->odbijenih_registracija += s.odbijenih_registracija;
    zbir->neuspelih_povezivanja += s.neuspelih_povezivanja;
    zbir->prekida_veze += s.prekida_veze;
}

/// Redni broj ishoda koji služi kao indeks u nizu brojača.
uint32_t Indeks(IshodZahteva ishod)
{
    return static_cast<uint32_t>(ishod);
}

/// Proverava zapise i brojače jednog uređaja. Vraća broj odgovora sa kašnjenjem.
uint32_t ProveriZapise(const Uredjaj& u, ZbirPotrosaca* z)
{
    if (u.pod == nullptr || u.zapisi == nullptr) {
        ++z->neslaganja;
        return 0;
    }

    uint32_t poslato = 0;
    uint32_t po_ishodu[_countof(z->ishod)] = {};
    for (uint32_t i = 0; i < u.pod->zahteva; ++i) {
        const ZapisZahteva& zapis = u.zapisi[i];
        if (zapis.req_id != 0) {
            ++poslato;
        }
        const uint32_t ishod = Indeks(zapis.ishod);
        if (ishod >= _countof(po_ishodu)) {
            ++z->neslaganja;
            continue;
        }
        ++po_ishodu[ishod];

        // Pogrešan req_id i pogrešan ishod istog zapisa su jedno neslaganje.
        if (zapis.req_id == 0) {
            if (zapis.ishod != IshodZahteva::NEPOSLAT) {
                ++z->neslaganja;
            }
        } else if (zapis.req_id != i + 1 || zapis.ishod < IshodZahteva::ODOBREN) {
            ++z->neslaganja;
        }
    }

    z->zapisa += poslato;
    for (uint32_t i = 0; i < _countof(po_ishodu); ++i) {
        z->ishod[i] += po_ishodu[i];
    }
    const uint32_t odobreno = po_ishodu[Indeks(IshodZahteva::ODOBREN)];
    const uint32_t odbijeno = po_ishodu[Indeks(IshodZahteva::ODBIJEN)];
    if (poslato != u.stat.poslato) ++z->neslaganja;
    if (odobreno != u.stat.odobreno) ++z->neslaganja;
    if (odbijeno != u.stat.odbijeno) ++z->neslaganja;
    if (po_ishodu[Indeks(IshodZahteva::IZGUBLJEN)] != u.stat.izgubljeno) ++z->neslaganja;
    if (po_ishodu[Indeks(IshodZahteva::PREKINUT)] != u.stat.prekinuto) ++z->neslaganja;
    if (po_ishodu[Indeks(IshodZahteva::NEPOSLAT)] != u.stat.neposlato) ++z->neslaganja;
    return odobreno + odbijeno;
}

/// Ispisuje kašnjenje u milisekundama, sa tačno tri decimale.
void IspisiKasnjenje(FILE* f, const char* ime, uint32_t us)
{
    fprintf(f, ", %s = %u.%03u ms", ime, us / 1000, us % 1000);
}

/// Ispisuje jednu raspodelu, uključujući i praznu kada nema odgovora.
void IspisiRaspodelu(FILE* f, const char* ime, const Raspodela& r)
{
    const uint32_t prosek = r.broj == 0 ? 0 : static_cast<uint32_t>(r.zbir / r.broj);
    fprintf(f, "%s: broj = %u", ime, r.broj);
    IspisiKasnjenje(f, "min", r.min);
    IspisiKasnjenje(f, "p50", r.p50);
    IspisiKasnjenje(f, "p95", r.p95);
    IspisiKasnjenje(f, "p99", r.p99);
    IspisiKasnjenje(f, "max", r.max);
    IspisiKasnjenje(f, "prosek", prosek);
    fprintf(f, "\n");
}

}  // namespace

bool Izvestaj_Saberi(const Uredjaj* uredjaji, uint32_t n, ZbirPotrosaca* z)
{
    memset(z, 0, sizeof(*z));
    z->uredjaja = n;
    uint64_t odgovora = 0;
    for (uint32_t i = 0; i < n; ++i) {
        const Uredjaj& u = uredjaji[i];
        DodajBrojace(&z->ukupno, u.stat);
        if (u.stat.registracija > 0) {
            ++z->registrovanih;
        }
        odgovora += ProveriZapise(u, z);
    }
    if (odgovora == 0) {
        return true;
    }
    if (odgovora > UINT32_MAX || odgovora > SIZE_MAX / sizeof(uint32_t)) {
        return false;
    }

    // Dva susedna niza daju i treći, zajednički, bez kopiranja uzoraka.
    const uint32_t broj = static_cast<uint32_t>(odgovora);
    uint32_t* kasnjenja = static_cast<uint32_t*>(malloc(sizeof(uint32_t) * broj));
    if (kasnjenja == nullptr) {
        return false;
    }
    const uint32_t odobrenih = z->ishod[Indeks(IshodZahteva::ODOBREN)];
    uint32_t sledeci_odobren = 0;
    uint32_t sledeci_odbijen = odobrenih;
    for (uint32_t i = 0; i < n; ++i) {
        const Uredjaj& u = uredjaji[i];
        if (u.pod == nullptr || u.zapisi == nullptr) {
            continue;
        }
        for (uint32_t j = 0; j < u.pod->zahteva; ++j) {
            const ZapisZahteva& zapis = u.zapisi[j];
            if (zapis.ishod == IshodZahteva::ODOBREN) {
                kasnjenja[sledeci_odobren++] = zapis.kasnjenje_us;
            } else if (zapis.ishod == IshodZahteva::ODBIJEN) {
                kasnjenja[sledeci_odbijen++] = zapis.kasnjenje_us;
            }
        }
    }
    Statistika_Raspodela(kasnjenja, odobrenih, &z->odobreni);
    Statistika_Raspodela(kasnjenja + odobrenih, broj - odobrenih, &z->odbijeni);
    Statistika_Raspodela(kasnjenja, broj, &z->odgovori);
    free(kasnjenja);
    return true;
}

void Izvestaj_Ispisi(FILE* f, const ZbirPotrosaca* z, uint64_t trajanje_ms)
{
    const StatistikaUredjaja& s = z->ukupno;
    fprintf(f, "Uredjaja: %u, registrovanih: %u, uspesnih registracija: %u\n",
            z->uredjaja, z->registrovanih, s.registracija);
    fprintf(f, "Poslato: %u, odobreno: %u, odbijeno: %u\n", s.poslato, s.odobreno, s.odbijeno);
    for (uint32_t i = 0; i < _countof(s.odbijeno_po_razlogu); ++i) {
        if (s.odbijeno_po_razlogu[i] != 0) {
            fprintf(f, "  %s: %u\n", Razlog_Ime(static_cast<Razlog>(i)), s.odbijeno_po_razlogu[i]);
        }
    }
    fprintf(f, "Izgubljeno: %u, zakasnelo: %u, duplikata: %u, nepoznatih odgovora: %u\n",
            s.izgubljeno, s.zakasnelo, s.duplikata, s.nepoznatih);
    fprintf(f, "Prekinuto: %u, neposlato: %u\n", s.prekinuto, s.neposlato);
    fprintf(f, "Primljeno REVOKE: %u, opozvano: %u, poslato RELEASE: %u\n",
            s.revoke, s.opozvano, s.release);
    fprintf(f, "Prekida veze: %u, neuspelih povezivanja: %u, odbijenih registracija: %u\n",
            s.prekida_veze, s.neuspelih_povezivanja, s.odbijenih_registracija);
    fprintf(f, "Neocekivanih poruka: %u, gresaka protokola: %u\n",
            s.neocekivanih, s.gresaka_protokola);

    IspisiRaspodelu(f, "Svi odgovori", z->odgovori);
    IspisiRaspodelu(f, "Odobreni", z->odobreni);
    IspisiRaspodelu(f, "Odbijeni", z->odbijeni);
    const uint64_t odgovora = static_cast<uint64_t>(s.odobreno) + s.odbijeno;
    const double po_sekundi = trajanje_ms == 0 ? 0.0
        : static_cast<double>(odgovora) * 1000.0 / static_cast<double>(trajanje_ms);
    fprintf(f, "Trajanje: %llu ms, odgovora u sekundi: %.2f\n",
            static_cast<unsigned long long>(trajanje_ms), po_sekundi);

    fprintf(f, "Provera: odobreno + odbijeno = poslato (%u + %u = %u), registrovano %u od %u, "
               "neposlato %u, izgubljenih %u, duplikata %u: %s",
            s.odobreno, s.odbijeno, s.poslato, z->registrovanih, z->uredjaja, s.neposlato,
            s.izgubljeno, s.duplikata, Izvestaj_Prolazi(z) ? "DA" : "NE");
    if (z->neslaganja != 0) {
        fprintf(f, " (neslaganja: %u)", z->neslaganja);
    }
    fprintf(f, "\n");
}

bool Izvestaj_Prolazi(const ZbirPotrosaca* z)
{
    const StatistikaUredjaja& s = z->ukupno;
    const uint64_t odgovora = static_cast<uint64_t>(s.odobreno) + s.odbijeno;
    return z->uredjaja > 0 && z->registrovanih == z->uredjaja && s.neposlato == 0 &&
           odgovora == s.poslato && s.izgubljeno == 0 && s.duplikata == 0 &&
           z->neslaganja == 0;
}

bool Izvestaj_UpisiCsv(const char* putanja, uint32_t krug, const Uredjaj* uredjaji, uint32_t n,
                       bool dopisi)
{
    FILE* f = nullptr;
    if (fopen_s(&f, putanja, dopisi ? "a" : "w") != 0) {
        return false;
    }
    if (!dopisi) {
        fprintf(f, "krug,uredjaj,req_id,snaga_w,ishod,razlog,poslat_ms,odgovor_ms,kraj_ms,"
                   "kasnjenje_us,zakasneo,opozvan\n");
    }
    for (uint32_t i = 0; i < n; ++i) {
        const Uredjaj& u = uredjaji[i];
        if (u.pod == nullptr || u.zapisi == nullptr) {
            continue;
        }
        for (uint32_t j = 0; j < u.pod->zahteva; ++j) {
            const ZapisZahteva& zapis = u.zapisi[j];
            if (zapis.req_id == 0) {
                continue;
            }
            fprintf(f, "%u,%u,%u,%u,%s,%s,%llu,%llu,%llu,%u,%d,%d\n",
                    krug, u.id, zapis.req_id, zapis.snaga, Ishod_Ime(zapis.ishod),
                    Razlog_Ime(zapis.razlog), static_cast<unsigned long long>(zapis.poslat_ms),
                    static_cast<unsigned long long>(zapis.odgovor_ms),
                    static_cast<unsigned long long>(zapis.kraj_ms), zapis.kasnjenje_us,
                    zapis.zakasneo ? 1 : 0, zapis.opozvan ? 1 : 0);
        }
    }
    const bool upisano = ferror(f) == 0;
    return fclose(f) == 0 && upisano;
}
