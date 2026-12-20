/**
 * @file putanja.cpp
 * Spajanje CSV-a Potrošača sa tragovima čvorova i izveštaj za stress test 2 (A7).
 */

#include "platforma.h"

#include "konfig.h"
#include "putanja.h"
#include "statistika.h"

#include <stdlib.h>
#include <string.h>

namespace {

constexpr int NAJVISE_POLJA = 12;

const char ZAGLAVLJE_TRAGA[] =
    "vreme_ms,cvor,posiljalac,req_id,snaga_w,odluka,razlog,up_req_id,cekao";
const char ZAGLAVLJE_POTROSACA[] =
    "krug,uredjaj,req_id,snaga_w,ishod,razlog,poslat_ms,odgovor_ms,kraj_ms,"
    "kasnjenje_us,zakasneo,opozvan";

/// Obezbeđuje mesto za još jedan element. Pri grešci niz ostaje nepromenjen.
template <typename T>
bool ObezbediMesto(T** niz, uint32_t broj, uint32_t* kapacitet)
{
    if (broj < *kapacitet) {
        return true;
    }
    if (*kapacitet > UINT32_MAX / 2) {
        return false;
    }
    const uint32_t novi = *kapacitet == 0 ? 1024 : *kapacitet * 2;
    T* prosiren = static_cast<T*>(realloc(*niz, novi * sizeof(T)));
    if (prosiren == nullptr) {
        return false;
    }
    *niz = prosiren;
    *kapacitet = novi;
    return true;
}

// ---------------------------------------------------------------------------------------------
// Čitanje CSV-a
// ---------------------------------------------------------------------------------------------

/// Obrađuje polja jednog reda. Vraća nullptr ako je red ispravan, a inače opis greške.
typedef const char* (*ObradaReda)(Putanje* p, char** polja);

bool ParsirajU64(const char* tekst, uint64_t* broj)
{
    uint64_t v = 0;
    if (*tekst == '\0') {
        return false;
    }
    for (const char* c = tekst; *c != '\0'; ++c) {
        if (*c < '0' || *c > '9') {
            return false;
        }
        const uint64_t cifra = static_cast<uint64_t>(*c - '0');
        if (v > (UINT64_MAX - cifra) / 10) {
            return false;
        }
        v = v * 10 + cifra;
    }
    *broj = v;
    return true;
}

bool ParsirajU32(const char* tekst, uint32_t* broj)
{
    return Konfig_ParsirajBroj(tekst, 0, UINT32_MAX, broj);
}

bool ParsirajRazlog(const char* tekst, Razlog* razlog)
{
    for (int i = 0; i <= static_cast<int>(Razlog::GASENJE); ++i) {
        *razlog = static_cast<Razlog>(i);
        if (strcmp(tekst, Razlog_Ime(*razlog)) == 0) {
            return true;
        }
    }
    return false;
}

bool ParsirajIshod(const char* tekst, IshodZahteva* ishod)
{
    for (int i = 0; i <= static_cast<int>(IshodZahteva::PREKINUT); ++i) {
        *ishod = static_cast<IshodZahteva>(i);
        if (strcmp(tekst, Ishod_Ime(*ishod)) == 0) {
            return true;
        }
    }
    return false;
}

/// Deli red na polja, u mestu. Vraća broj polja, ili NAJVISE_POLJA + 1 ako ih je previše.
int PodeliPolja(char* red, char** polja)
{
    int broj = 0;
    for (char* pocetak = red; pocetak != nullptr;) {
        if (broj == NAJVISE_POLJA) {
            return NAJVISE_POLJA + 1;
        }
        polja[broj++] = pocetak;
        char* zarez = strchr(pocetak, ',');
        if (zarez != nullptr) {
            *zarez++ = '\0';
        }
        pocetak = zarez;
    }
    return broj;
}

/// Čita fajl red po red. Zaglavlje mora da bude tačno `zaglavlje`, pa se promena formata vidi
/// kao greška, a ne kao pogrešni rezultati.
bool UcitajCsv(Putanje* p, const char* putanja, const char* zaglavlje, int br_polja,
               ObradaReda obradi, char* greska, size_t kap)
{
    FILE* f = nullptr;
    if (fopen_s(&f, putanja, "r") != 0) {
        snprintf(greska, kap, "fajl ne moze da se otvori: %s", putanja);
        return false;
    }
    char red[512];
    uint32_t broj_reda = 0;
    const char* problem = nullptr;
    while (problem == nullptr && fgets(red, sizeof(red), f) != nullptr) {
        ++broj_reda;
        size_t duzina = strlen(red);
        if (duzina == sizeof(red) - 1 && red[duzina - 1] != '\n') {
            problem = "red je predugacak";
            break;
        }
        while (duzina > 0 && (red[duzina - 1] == '\n' || red[duzina - 1] == '\r')) {
            red[--duzina] = '\0';
        }
        if (broj_reda == 1) {
            problem = strcmp(red, zaglavlje) == 0 ? nullptr : "neocekivano zaglavlje";
            continue;
        }
        char* polja[NAJVISE_POLJA];
        problem = PodeliPolja(red, polja) == br_polja ? obradi(p, polja) : "pogresan broj polja";
    }
    if (problem == nullptr && ferror(f) != 0) {
        problem = "greska pri citanju";
    } else if (problem == nullptr && broj_reda == 0) {
        problem = "fajl je prazan";
    }
    fclose(f);
    if (problem != nullptr) {
        snprintf(greska, kap, "%s, red %u: %s", putanja, broj_reda, problem);
        return false;
    }
    return true;
}

/// Red iz traga čvora.
const char* ObradiRedTraga(Putanje* p, char** polja)
{
    ZapisCvora z = {};
    uint32_t cekao = 0;
    if (!ParsirajU64(polja[0], &z.vreme_ms) || !ParsirajU32(polja[1], &z.cvor) ||
        !ParsirajU32(polja[2], &z.posiljalac) || !ParsirajU32(polja[3], &z.req_id) ||
        !ParsirajU32(polja[4], &z.snaga) || !ParsirajU32(polja[7], &z.up_req_id) ||
        !Konfig_ParsirajBroj(polja[8], 0, 1, &cekao)) {
        return "neispravan broj";
    }
    if (!ParsirajRazlog(polja[6], &z.razlog)) {
        return "nepoznat razlog";
    }
    if (strcmp(polja[5], z.razlog == Razlog::OK ? "odobreno" : "odbijeno") != 0) {
        return "odluka i razlog se ne slazu";
    }
    z.cekao = cekao != 0;
    return Putanje_DodajZapis(p, &z) ? nullptr : "nema memorije";
}

/// Red iz CSV-a Potrošača. Polja kraj_ms, zakasneo i opozvan ovde nisu potrebna.
const char* ObradiRedPotrosaca(Putanje* p, char** polja)
{
    ZahtevUredjaja z = {};
    if (!ParsirajU32(polja[0], &z.krug) || !ParsirajU32(polja[1], &z.uredjaj) ||
        !ParsirajU32(polja[2], &z.req_id) || !ParsirajU32(polja[3], &z.snaga) ||
        !ParsirajU64(polja[6], &z.poslat_ms) || !ParsirajU64(polja[7], &z.odgovor_ms) ||
        !ParsirajU32(polja[9], &z.kasnjenje_us)) {
        return "neispravan broj";
    }
    if (!ParsirajIshod(polja[4], &z.ishod) || !ParsirajRazlog(polja[5], &z.razlog)) {
        return "nepoznat ishod ili razlog";
    }
    return Putanje_DodajZahtev(p, &z) ? nullptr : "nema memorije";
}

// ---------------------------------------------------------------------------------------------
// Određivanje putanje
// ---------------------------------------------------------------------------------------------

/// Redni broj (od 1) jedinog zapisa sa datim ključem čije je vreme u [od_ms, do_ms]. Vraća 0 ako
/// takvog zapisa nema ili ih je više.
uint32_t Nadji(const Putanje* p, uint32_t posiljalac, uint32_t req_id, uint64_t od_ms,
               uint64_t do_ms)
{
    const uint32_t* prvi = static_cast<const uint32_t*>(
        HashMap_Nadji(&p->indeks, HashMap_SloziKljuc(posiljalac, req_id)));
    uint32_t nadjen = 0;
    for (uint32_t i = prvi != nullptr ? *prvi : 0; i != 0; i = p->zapisi[i - 1].sledeci) {
        const uint64_t vreme = p->zapisi[i - 1].vreme_ms;
        if (vreme >= od_ms && vreme <= do_ms) {
            if (nadjen != 0) {
                return 0;
            }
            nadjen = i;
        }
    }
    return nadjen;
}

/// Grupa odobrenog zahteva čiji su zapisi već nađeni. `cela` je false ako neki zapis nedostaje.
GrupaPutanje GrupaOdobrenog(const Putanje* p, const ZahtevUredjaja* z, bool cela)
{
    if (z->dubina == 0 || !cela || p->zapisi[z->zapisi[0] - 1].snaga != z->snaga) {
        return GrupaPutanje::BEZ_PUTANJE;
    }
    for (uint32_t i = 0; i < z->dubina; ++i) {
        // Dete može da odobri zahtev iz snage koja se oslobodila i kada je njegov upit odbijen.
        // Tada se ne zna odakle je snaga.
        if (p->zapisi[z->zapisi[i] - 1].razlog != Razlog::OK) {
            return GrupaPutanje::BEZ_PUTANJE;
        }
    }
    const ZapisCvora* poslednji = &p->zapisi[z->zapisi[z->dubina - 1] - 1];
    if (poslednji->up_req_id != 0) {
        return GrupaPutanje::IZVOR;
    }
    if (poslednji->cekao) {
        return GrupaPutanje::POKRIVEN;
    }
    if (z->dubina == 1) {
        return GrupaPutanje::LOKALNO;
    }
    return poslednji->cvor == p->koren_id ? GrupaPutanje::KOREN : GrupaPutanje::MEDJUCVOR;
}

void OdrediJedan(const Putanje* p, ZahtevUredjaja* z)
{
    z->dubina = 0;
    const uint64_t odgovor = z->odgovor_ms != 0 ? z->odgovor_ms : UINT64_MAX;
    uint32_t i = Nadji(p, z->uredjaj, z->req_id, z->poslat_ms, odgovor);
    bool cela = i != 0;
    while (i != 0) {
        const ZapisCvora* c = &p->zapisi[i - 1];
        z->zapisi[z->dubina++] = i;
        if (c->up_req_id == 0 || c->cvor == p->koren_id) {
            break;
        }
        // Dete čiji je zahtev istekao odlučuje pre roditelja, pa tada nema gornje granice.
        const uint64_t najkasnije = c->razlog == Razlog::OK ? c->vreme_ms : UINT64_MAX;
        i = z->dubina < PUTANJA_NAJVISE_CVOROVA
                ? Nadji(p, c->cvor, c->up_req_id, z->poslat_ms, najkasnije)
                : 0;
        cela = i != 0;
    }

    switch (z->ishod) {
    case IshodZahteva::ODOBREN:
        z->grupa = GrupaOdobrenog(p, z, cela);
        break;
    case IshodZahteva::ODBIJEN:
        z->grupa = z->razlog == Razlog::ROK ? GrupaPutanje::ISTEKAO : GrupaPutanje::ODBIJEN;
        break;
    case IshodZahteva::IZGUBLJEN:
        z->grupa = GrupaPutanje::IZGUBLJEN;
        break;
    default:
        z->grupa = GrupaPutanje::PREKINUT;
        break;
    }
}

// ---------------------------------------------------------------------------------------------
// Izveštaj
// ---------------------------------------------------------------------------------------------

bool JeOdobrena(GrupaPutanje grupa)
{
    return grupa <= GrupaPutanje::BEZ_PUTANJE;
}

/// Dubina ima smisla samo kada se zna ko je odobrio zahtev.
uint32_t DubinaZaIspis(const ZahtevUredjaja* z)
{
    return z->grupa <= GrupaPutanje::IZVOR ? z->dubina : 0;
}

/// Redosled redova izveštaja: ulazni agregator, pa grupa, pa dubina.
uint64_t KljucReda(const Putanje* p, const ZahtevUredjaja* z)
{
    return HashMap_SloziKljuc(Putanje_UlazniCvor(p, z),
                              static_cast<uint32_t>(z->grupa) * 256u + DubinaZaIspis(z));
}

void IspisiRed(FILE* f, uint64_t kljuc, uint32_t* uzorci, uint32_t broj)
{
    Raspodela r;
    Statistika_Raspodela(uzorci, broj, &r);
    const uint32_t nizi = static_cast<uint32_t>(kljuc);
    char dubina[12] = "-";
    if (nizi % 256u != 0) {
        snprintf(dubina, sizeof(dubina), "%u", nizi % 256u);
    }
    fprintf(f, "%-8u %-12s %6s %8u %10.3f %10.3f %10.3f %10.3f\n",
            static_cast<uint32_t>(kljuc >> 32), Grupa_Ime(static_cast<GrupaPutanje>(nizi / 256u)),
            dubina, r.broj, r.p50 / 1000.0, r.p95 / 1000.0, r.p99 / 1000.0, r.max / 1000.0);
}

}  // namespace

const char* Grupa_Ime(GrupaPutanje grupa)
{
    switch (grupa) {
    case GrupaPutanje::LOKALNO:     return "lokalno";
    case GrupaPutanje::MEDJUCVOR:   return "medjucvor";
    case GrupaPutanje::KOREN:       return "koren";
    case GrupaPutanje::IZVOR:       return "izvor";
    case GrupaPutanje::POKRIVEN:    return "pokriven";
    case GrupaPutanje::BEZ_PUTANJE: return "bez_putanje";
    case GrupaPutanje::ODBIJEN:     return "odbijen";
    case GrupaPutanje::ISTEKAO:     return "istekao";
    case GrupaPutanje::IZGUBLJEN:   return "izgubljen";
    case GrupaPutanje::PREKINUT:    return "prekinut";
    }
    return "?";
}

bool Putanje_Inicijalizuj(Putanje* p, uint32_t koren_id)
{
    *p = {};
    p->koren_id = koren_id;
    return HashMap_Inicijalizuj(&p->indeks, sizeof(uint32_t), 1024);
}

void Putanje_Oslobodi(Putanje* p)
{
    free(p->zapisi);
    free(p->zahtevi);
    HashMap_Oslobodi(&p->indeks);
    *p = {};
}

bool Putanje_DodajZapis(Putanje* p, const ZapisCvora* zapis)
{
    if (!ObezbediMesto(&p->zapisi, p->br_zapisa, &p->kap_zapisa)) {
        return false;
    }
    const uint32_t redni = p->br_zapisa + 1;
    const uint64_t kljuc = HashMap_SloziKljuc(zapis->posiljalac, zapis->req_id);
    uint32_t* poslednji = static_cast<uint32_t*>(HashMap_Nadji(&p->indeks, kljuc));
    const uint32_t prethodni = poslednji != nullptr ? *poslednji : 0;
    if (poslednji != nullptr) {
        *poslednji = redni;
    } else if (HashMap_Dodaj(&p->indeks, kljuc, &redni) == nullptr) {
        return false;
    }
    p->zapisi[p->br_zapisa] = *zapis;
    p->zapisi[p->br_zapisa].sledeci = prethodni;
    p->br_zapisa = redni;
    return true;
}

bool Putanje_DodajZahtev(Putanje* p, const ZahtevUredjaja* zahtev)
{
    if (!ObezbediMesto(&p->zahtevi, p->br_zahteva, &p->kap_zahteva)) {
        return false;
    }
    ZahtevUredjaja* z = &p->zahtevi[p->br_zahteva++];
    *z = *zahtev;
    z->grupa = GrupaPutanje::BEZ_PUTANJE;
    z->dubina = 0;
    return true;
}

bool Putanje_UcitajTrag(Putanje* p, const char* putanja, char* greska, size_t kap)
{
    return UcitajCsv(p, putanja, ZAGLAVLJE_TRAGA, 9, ObradiRedTraga, greska, kap);
}

bool Putanje_UcitajPotrosac(Putanje* p, const char* putanja, char* greska, size_t kap)
{
    return UcitajCsv(p, putanja, ZAGLAVLJE_POTROSACA, 12, ObradiRedPotrosaca, greska, kap);
}

void Putanje_Odredi(Putanje* p)
{
    for (uint32_t i = 0; i < p->br_zahteva; ++i) {
        OdrediJedan(p, &p->zahtevi[i]);
    }
}

uint32_t Putanje_UlazniCvor(const Putanje* p, const ZahtevUredjaja* zahtev)
{
    return zahtev->dubina > 0 ? p->zapisi[zahtev->zapisi[0] - 1].cvor : 0;
}

uint32_t Putanje_Broj(const Putanje* p, GrupaPutanje grupa, uint32_t ulaz)
{
    uint32_t broj = 0;
    for (uint32_t i = 0; i < p->br_zahteva; ++i) {
        const ZahtevUredjaja* z = &p->zahtevi[i];
        if (z->grupa == grupa && (ulaz == 0 || Putanje_UlazniCvor(p, z) == ulaz)) {
            ++broj;
        }
    }
    return broj;
}

bool Putanje_CiljDostignut(const Putanje* p, GrupaPutanje grupa, uint32_t najmanje)
{
    for (uint32_t i = 0; i < p->br_zahteva; ++i) {
        if (p->zahtevi[i].grupa == GrupaPutanje::BEZ_PUTANJE && p->zahtevi[i].dubina == 0) {
            return false;
        }
    }
    // Ulazni agregatori se obilaze po rastućem id-ju; ima ih malo, pa je višestruki prolaz u redu.
    uint32_t prethodni = 0;
    for (;;) {
        uint32_t ulaz = UINT32_MAX;
        for (uint32_t i = 0; i < p->br_zahteva; ++i) {
            const uint32_t cvor = Putanje_UlazniCvor(p, &p->zahtevi[i]);
            if (cvor > prethodni && cvor < ulaz) {
                ulaz = cvor;
            }
        }
        if (ulaz == UINT32_MAX) {
            return prethodni != 0;
        }
        if (Putanje_Broj(p, grupa, ulaz) < najmanje) {
            return false;
        }
        prethodni = ulaz;
    }
}

bool Putanje_IspisiIzvestaj(FILE* f, const Putanje* p)
{
    fprintf(f, "Zahteva: %u, zapisa cvorova: %u\n", p->br_zahteva, p->br_zapisa);
    for (uint32_t g = 0; g < BROJ_GRUPA; ++g) {
        const GrupaPutanje grupa = static_cast<GrupaPutanje>(g);
        fprintf(f, "  %-12s %u\n", Grupa_Ime(grupa), Putanje_Broj(p, grupa, 0));
    }

    if (p->br_zahteva == 0) {
        return true;
    }
    uint32_t* uzorci = static_cast<uint32_t*>(malloc(p->br_zahteva * sizeof(uint32_t)));
    if (uzorci == nullptr) {
        return false;
    }
    fprintf(f, "\nKasnjenje odobrenih zahteva (ms)\n%-8s %-12s %6s %8s %10s %10s %10s %10s\n",
            "ulaz", "grupa", "dubina", "broj", "p50", "p95", "p99", "max");
    // Redovi se ispisuju rastuće po ključu: u svakom prolazu najmanji koji još nije ispisan.
    uint64_t od = 0;
    for (;;) {
        uint64_t kljuc = UINT64_MAX;
        uint32_t broj = 0;
        for (uint32_t i = 0; i < p->br_zahteva; ++i) {
            const ZahtevUredjaja* z = &p->zahtevi[i];
            const uint64_t k = KljucReda(p, z);
            if (!JeOdobrena(z->grupa) || k < od || k > kljuc) {
                continue;
            }
            if (k < kljuc) {
                kljuc = k;
                broj = 0;
            }
            uzorci[broj++] = z->kasnjenje_us;
        }
        if (broj == 0) {
            break;
        }
        IspisiRed(f, kljuc, uzorci, broj);
        od = kljuc + 1;
    }
    free(uzorci);
    return true;
}

uint32_t Putanje_IspisiZahtev(FILE* f, const Putanje* p, uint32_t uredjaj, uint32_t req_id)
{
    uint32_t nadjeno = 0;
    for (uint32_t i = 0; i < p->br_zahteva; ++i) {
        const ZahtevUredjaja* z = &p->zahtevi[i];
        if (z->uredjaj != uredjaj || z->req_id != req_id) {
            continue;
        }
        ++nadjeno;
        fprintf(f, "\nKrug %u, uredjaj %u, req_id %u: %u.%03u kW, %s (%s), grupa %s, %.3f ms\n",
                z->krug, z->uredjaj, z->req_id, z->snaga / 1000, z->snaga % 1000,
                Ishod_Ime(z->ishod), Razlog_Ime(z->razlog), Grupa_Ime(z->grupa),
                z->kasnjenje_us / 1000.0);
        fprintf(f, "%8s %8s %11s %10s %12s %-9s %-14s %10s\n", "posle_ms", "cvor", "posiljalac",
                "req_id", "snaga_w", "odluka", "razlog", "up_req_id");
        for (uint32_t d = 0; d < z->dubina; ++d) {
            const ZapisCvora* c = &p->zapisi[z->zapisi[d] - 1];
            fprintf(f, "%8llu %8u %11u %10u %12u %-9s %-14s %10u%s\n",
                    static_cast<unsigned long long>(c->vreme_ms - z->poslat_ms), c->cvor,
                    c->posiljalac, c->req_id, c->snaga,
                    c->razlog == Razlog::OK ? "odobreno" : "odbijeno", Razlog_Ime(c->razlog),
                    c->up_req_id, c->cekao && c->up_req_id == 0 ? "  (cekao bez novog upita)" : "");
        }
        if (z->grupa == GrupaPutanje::IZVOR) {
            fprintf(f, "Upit %u korena otisao je Izvoru.\n",
                    p->zapisi[z->zapisi[z->dubina - 1] - 1].up_req_id);
        }
    }
    return nadjeno;
}

bool Putanje_UpisiCsv(const Putanje* p, const char* putanja)
{
    FILE* f = nullptr;
    if (fopen_s(&f, putanja, "w") != 0) {
        return false;
    }
    fprintf(f, "krug,uredjaj,req_id,snaga_w,ishod,razlog,kasnjenje_us,grupa,dubina,putanja\n");
    for (uint32_t i = 0; i < p->br_zahteva; ++i) {
        const ZahtevUredjaja* z = &p->zahtevi[i];
        fprintf(f, "%u,%u,%u,%u,%s,%s,%u,%s,%u,", z->krug, z->uredjaj, z->req_id, z->snaga,
                Ishod_Ime(z->ishod), Razlog_Ime(z->razlog), z->kasnjenje_us, Grupa_Ime(z->grupa),
                z->dubina);
        for (uint32_t d = 0; d < z->dubina; ++d) {
            fprintf(f, d == 0 ? "%u" : ">%u", p->zapisi[z->zapisi[d] - 1].cvor);
        }
        fprintf(f, z->grupa == GrupaPutanje::IZVOR ? ">0\n" : "\n");
    }
    const bool upisano = ferror(f) == 0;
    return fclose(f) == 0 && upisano;
}
