/**
 * @file test_izvestaj.cpp
 * Provera zbira, ispisa i CSV izveštaja Potrošača (K10) bez pokretanja niti uređaja.
 */

#include "platforma.h"
#include "izvestaj.h"
#include "test_okvir.h"

#include <string.h>

namespace {

/// Priprema uređaj sa lokalnim podešavanjima i zapisima testa.
Uredjaj NapraviUredjaj(uint32_t id, const UredjajPodesavanja* pod, ZapisZahteva* zapisi)
{
    Uredjaj u;
    memset(&u, 0, sizeof(u));
    u.id = id;
    u.pod = pod;
    u.zapisi = zapisi;
    return u;
}

/// Pravi zapis sa zadatim ishodom i kašnjenjem.
ZapisZahteva Zapis(uint32_t req_id, IshodZahteva ishod, uint32_t us = 0, Razlog razlog = Razlog::OK)
{
    ZapisZahteva zapis = {};
    zapis.req_id = req_id;
    zapis.ishod = ishod;
    zapis.kasnjenje_us = us;
    zapis.razlog = razlog;
    return zapis;
}

struct PrivremeniFajl {
    char putanja[MAX_PATH] = {};
    FILE* f = nullptr;

    /// Rezerviše jedinstveno ime u tekućem direktorijumu.
    PrivremeniFajl()
    {
        if (GetTempFileNameA(".", "izv", 0, putanja) == 0) {
            putanja[0] = '\0';
        }
    }

    /// Zatvara i briše fajl i kada PROVERI prekine test.
    ~PrivremeniFajl()
    {
        if (f != nullptr) fclose(f);
        if (putanja[0] != '\0') remove(putanja);
    }

    PrivremeniFajl(const PrivremeniFajl&) = delete;
    PrivremeniFajl& operator=(const PrivremeniFajl&) = delete;
};

/// Čita ceo ispis i vraća pokazivač na njegov poslednji red bez završnog znaka novog reda.
const char* ProcitajIspis(const ZbirPotrosaca* z, uint64_t trajanje_ms, char* tekst, size_t kap)
{
    PrivremeniFajl fajl;
    if (fajl.putanja[0] == '\0' || fopen_s(&fajl.f, fajl.putanja, "w+") != 0) {
        return nullptr;
    }
    Izvestaj_Ispisi(fajl.f, z, trajanje_ms);
    if (ferror(fajl.f) || fseek(fajl.f, 0, SEEK_SET) != 0) {
        return nullptr;
    }
    const size_t n = fread(tekst, 1, kap, fajl.f);
    if (ferror(fajl.f) || !feof(fajl.f) || n == 0 || tekst[n - 1] != '\n') {
        return nullptr;
    }
    tekst[n - 1] = '\0';
    const char* kraj = strrchr(tekst, '\n');
    return kraj != nullptr ? kraj + 1 : tekst;
}

}  // namespace

/// Zbir obuhvata sve brojače, a raspodele samo odgovore na vreme.
TEST(Izvestaj_DvaUredjaja)
{
    UredjajPodesavanja pod = {};
    pod.zahteva = 5;
    ZapisZahteva prvi[] = {
        Zapis(1, IshodZahteva::ODOBREN, 1100),
        Zapis(2, IshodZahteva::ODBIJEN, 800, Razlog::ROK),
        Zapis(3, IshodZahteva::IZGUBLJEN),
        Zapis(4, IshodZahteva::ODOBREN, 400),
        {}
    };
    prvi[0].opozvan = true;
    prvi[2].zakasneo = true;
    ZapisZahteva drugi[] = {
        Zapis(1, IshodZahteva::ODBIJEN, 50, Razlog::BUDZET),
        Zapis(2, IshodZahteva::ODOBREN, 600),
        Zapis(3, IshodZahteva::ODBIJEN, 1400, Razlog::ROK),
        Zapis(4, IshodZahteva::PREKINUT),
        Zapis(5, IshodZahteva::ODOBREN, 700)
    };
    Uredjaj u[] = {NapraviUredjaj(1000, &pod, prvi), NapraviUredjaj(1001, &pod, drugi)};
    StatistikaUredjaja& a = u[0].stat;
    a.poslato = 4;
    a.odobreno = 2;
    a.odbijeno = 1;
    a.odbijeno_po_razlogu[static_cast<uint32_t>(Razlog::ROK)] = 1;
    a.izgubljeno = 1;
    a.neposlato = 1;
    a.zakasnelo = 1;
    a.duplikata = 2;
    a.revoke = 1;
    a.opozvano = 1;
    a.release = 1;
    a.registracija = 1;
    a.odbijenih_registracija = 3;
    StatistikaUredjaja& b = u[1].stat;
    b.poslato = 5;
    b.odobreno = 2;
    b.odbijeno = 2;
    b.odbijeno_po_razlogu[static_cast<uint32_t>(Razlog::ROK)] = 1;
    b.odbijeno_po_razlogu[static_cast<uint32_t>(Razlog::BUDZET)] = 1;
    b.prekinuto = 1;
    b.nepoznatih = 4;
    b.release = 2;
    b.neocekivanih = 5;
    b.gresaka_protokola = 1;
    b.registracija = 2;
    b.neuspelih_povezivanja = 6;
    b.prekida_veze = 1;

    ZbirPotrosaca z;
    PROVERI(Izvestaj_Saberi(u, 2, &z));
    PROVERI_JEDNAKO(0, z.neslaganja);
    PROVERI_JEDNAKO(2, z.uredjaja);
    PROVERI_JEDNAKO(2, z.registrovanih);
    PROVERI_JEDNAKO(9, z.zapisa);
    const uint32_t ishodi[] = {1, 0, 4, 3, 1, 1};
    const uint32_t razlozi[] = {0, 1, 0, 2, 0, 0};
    for (uint32_t i = 0; i < 6; ++i) {
        PROVERI_JEDNAKO(ishodi[i], z.ishod[i]);
        PROVERI_JEDNAKO(razlozi[i], z.ukupno.odbijeno_po_razlogu[i]);
    }
    const StatistikaUredjaja& s = z.ukupno;
    PROVERI_JEDNAKO(9, s.poslato);
    PROVERI_JEDNAKO(4, s.odobreno);
    PROVERI_JEDNAKO(3, s.odbijeno);
    PROVERI_JEDNAKO(1, s.izgubljeno);
    PROVERI_JEDNAKO(1, s.prekinuto);
    PROVERI_JEDNAKO(1, s.neposlato);
    PROVERI_JEDNAKO(1, s.zakasnelo);
    PROVERI_JEDNAKO(2, s.duplikata);
    PROVERI_JEDNAKO(4, s.nepoznatih);
    PROVERI_JEDNAKO(1, s.revoke);
    PROVERI_JEDNAKO(1, s.opozvano);
    PROVERI_JEDNAKO(3, s.release);
    PROVERI_JEDNAKO(5, s.neocekivanih);
    PROVERI_JEDNAKO(1, s.gresaka_protokola);
    PROVERI_JEDNAKO(3, s.registracija);
    PROVERI_JEDNAKO(3, s.odbijenih_registracija);
    PROVERI_JEDNAKO(6, s.neuspelih_povezivanja);
    PROVERI_JEDNAKO(1, s.prekida_veze);

    PROVERI_JEDNAKO(7, z.odgovori.broj);
    PROVERI_JEDNAKO(50, z.odgovori.min);
    PROVERI_JEDNAKO(700, z.odgovori.p50);
    PROVERI_JEDNAKO(1400, z.odgovori.max);
    PROVERI_JEDNAKO(4, z.odobreni.broj);
    PROVERI_JEDNAKO(400, z.odobreni.min);
    PROVERI_JEDNAKO(600, z.odobreni.p50);
    PROVERI_JEDNAKO(1100, z.odobreni.max);
    PROVERI_JEDNAKO(3, z.odbijeni.broj);
    PROVERI_JEDNAKO(50, z.odbijeni.min);
    PROVERI_JEDNAKO(800, z.odbijeni.p50);
    PROVERI_JEDNAKO(1400, z.odbijeni.max);
}

/// Greške dva brojača se poništavaju u zbiru, ali se proveravaju po uređaju.
TEST(Izvestaj_NeslaganjaBrojaca)
{
    UredjajPodesavanja pod = {};
    pod.zahteva = 1;
    ZapisZahteva zapisi[] = {Zapis(1, IshodZahteva::ODOBREN, 27), Zapis(1, IshodZahteva::ODOBREN, 13)};
    Uredjaj u[] = {NapraviUredjaj(1000, &pod, zapisi), NapraviUredjaj(1001, &pod, zapisi + 1)};
    u[0].stat.poslato = 1;
    u[1].stat.poslato = 1;
    u[1].stat.odobreno = 2;
    ZbirPotrosaca z;
    PROVERI(Izvestaj_Saberi(u, 1, &z));
    PROVERI_JEDNAKO(1, z.neslaganja);
    PROVERI_JEDNAKO(1, z.odobreni.broj);
    PROVERI_JEDNAKO(27, z.odobreni.min);
    PROVERI_JEDNAKO(0, z.odbijeni.broj);
    PROVERI(Izvestaj_Saberi(u, 2, &z));
    PROVERI_JEDNAKO(2, z.neslaganja);
}

/// Jedan pogrešan zapis daje jedno neslaganje čak i kada su pogrešni i ID i ishod.
TEST(Izvestaj_NeispravniZapisi)
{
    UredjajPodesavanja pod = {};
    pod.zahteva = 1;
    ZapisZahteva zapis = Zapis(1, IshodZahteva::CEKA);
    Uredjaj u = NapraviUredjaj(1000, &pod, &zapis);
    u.stat.poslato = 1;
    ZbirPotrosaca z;
    PROVERI(Izvestaj_Saberi(&u, 1, &z));
    PROVERI_JEDNAKO(1, z.neslaganja);
    PROVERI_JEDNAKO(1, z.ishod[static_cast<uint32_t>(IshodZahteva::CEKA)]);

    zapis.req_id = 2;
    PROVERI(Izvestaj_Saberi(&u, 1, &z));
    PROVERI_JEDNAKO(1, z.neslaganja);
    zapis.ishod = IshodZahteva::PREKINUT;
    u.stat.prekinuto = 1;
    PROVERI(Izvestaj_Saberi(&u, 1, &z));
    PROVERI_JEDNAKO(1, z.neslaganja);

    zapis = Zapis(1, static_cast<IshodZahteva>(6));
    u.stat.prekinuto = 0;
    PROVERI(Izvestaj_Saberi(&u, 1, &z));
    PROVERI_JEDNAKO(1, z.neslaganja);
    PROVERI_JEDNAKO(1, z.zapisa);
    for (uint32_t broj : z.ishod) {
        PROVERI_JEDNAKO(0, broj);
    }

    zapis = Zapis(0, IshodZahteva::CEKA);
    u.stat.poslato = 0;
    PROVERI(Izvestaj_Saberi(&u, 1, &z));
    PROVERI_JEDNAKO(1, z.neslaganja);
    PROVERI_JEDNAKO(0, z.zapisa);

    zapis = Zapis(1, IshodZahteva::NEPOSLAT);
    u.stat.poslato = 1;
    u.stat.neposlato = 1;
    PROVERI(Izvestaj_Saberi(&u, 1, &z));
    PROVERI_JEDNAKO(1, z.neslaganja);
}

/// Kada nedostaju zapisi ili podešavanja, brojači se ipak sabiraju.
TEST(Izvestaj_NedostajuPodaci)
{
    UredjajPodesavanja pod = {};
    pod.zahteva = 1;
    ZapisZahteva zapis = {};
    Uredjaj u[] = {NapraviUredjaj(1000, &pod, nullptr), NapraviUredjaj(1001, nullptr, &zapis)};
    u[0].stat.poslato = 3;
    u[0].stat.registracija = 2;
    u[1].stat.neposlato = 1;
    ZbirPotrosaca z;
    PROVERI(Izvestaj_Saberi(u, 2, &z));
    PROVERI_JEDNAKO(2, z.neslaganja);
    PROVERI_JEDNAKO(3, z.ukupno.poslato);
    PROVERI_JEDNAKO(1, z.ukupno.neposlato);
    PROVERI_JEDNAKO(1, z.registrovanih);
    PROVERI_JEDNAKO(0, z.zapisa);
}

/// Prazan krug briše i prethodne vrednosti u zbiru.
TEST(Izvestaj_BezUredjaja)
{
    ZbirPotrosaca z;
    memset(&z, 0xFF, sizeof(z));
    PROVERI(Izvestaj_Saberi(nullptr, 0, &z));
    PROVERI_JEDNAKO(0, z.uredjaja);
    PROVERI_JEDNAKO(0, z.registrovanih);
    PROVERI_JEDNAKO(0, z.ukupno.poslato);
    PROVERI_JEDNAKO(0, z.zapisa);
    PROVERI_JEDNAKO(0, z.neslaganja);
    PROVERI_JEDNAKO(0, z.odgovori.broj);
    PROVERI_JEDNAKO(0, z.odobreni.broj);
    PROVERI_JEDNAKO(0, z.odbijeni.broj);
}

/// Ispis sadrži kašnjenja u ms i samo razloge sa odbijenim zahtevima.
TEST(Izvestaj_IspisIProvera)
{
    UredjajPodesavanja pod = {};
    pod.zahteva = 2;
    ZapisZahteva zapisi[] = {
        Zapis(1, IshodZahteva::ODOBREN, 5),
        Zapis(2, IshodZahteva::ODBIJEN, 1234, Razlog::BUDZET)
    };
    Uredjaj u = NapraviUredjaj(1000, &pod, zapisi);
    u.stat.registracija = 1;
    u.stat.poslato = 2;
    u.stat.odobreno = 1;
    u.stat.odbijeno = 1;
    u.stat.odbijeno_po_razlogu[static_cast<uint32_t>(Razlog::BUDZET)] = 1;
    ZbirPotrosaca z;
    PROVERI(Izvestaj_Saberi(&u, 1, &z));
    char tekst[4096];
    const char* red = ProcitajIspis(&z, 500, tekst, sizeof(tekst));
    PROVERI(red != nullptr && strstr(red, ": DA") != nullptr);
    PROVERI(strcmp(red, "Provera: odobreno + odbijeno = poslato (1 + 1 = 2), "
                        "registrovano 1 od 1, neposlato 0, izgubljenih 0, duplikata 0: DA") == 0);
    PROVERI(Izvestaj_Prolazi(&z));
    PROVERI(strstr(tekst, "p95 = 1.234 ms") != nullptr);
    PROVERI(strstr(tekst, "0.005 ms") != nullptr);
    PROVERI(strstr(tekst, "BUDZET") != nullptr);
    PROVERI(strstr(tekst, "BEZ_RODITELJA") == nullptr);
    PROVERI(strstr(tekst, "odgovora u sekundi: 4.00") != nullptr);

    z.ukupno.izgubljeno = 1;
    red = ProcitajIspis(&z, 500, tekst, sizeof(tekst));
    PROVERI(red != nullptr && strstr(red, ": NE") != nullptr);
    z.ukupno.izgubljeno = 0;
    z.ukupno.duplikata = 1;
    red = ProcitajIspis(&z, 500, tekst, sizeof(tekst));
    PROVERI(red != nullptr && strstr(red, ": NE") != nullptr);
    z.ukupno.duplikata = 0;
    z.neslaganja = 3;
    red = ProcitajIspis(&z, 0, tekst, sizeof(tekst));
    PROVERI(red != nullptr && strstr(red, ": NE (neslaganja: 3)") != nullptr);
    PROVERI(strstr(tekst, "odgovora u sekundi: 0.00") != nullptr);
    z.neslaganja = 0;
    z.ukupno.poslato = 3;
    red = ProcitajIspis(&z, 500, tekst, sizeof(tekst));
    PROVERI(red != nullptr && strstr(red, ": NE") != nullptr);
    PROVERI(!Izvestaj_Prolazi(&z));
}

/// Test koji nije urađen ne prolazi: agregator ne radi, pa nijedan uređaj nije registrovan i
/// nijedan zahtev nije poslat (0 + 0 = 0 bez gubitaka ipak nije "DA").
TEST(Izvestaj_ProveraTraziRegistracijuISveZahteve)
{
    UredjajPodesavanja pod = {};
    pod.zahteva = 2;
    ZapisZahteva zapisi[2] = {};
    Uredjaj u = NapraviUredjaj(1000, &pod, zapisi);
    u.stat.neposlato = 2;
    u.stat.neuspelih_povezivanja = 10;
    ZbirPotrosaca z;
    PROVERI(Izvestaj_Saberi(&u, 1, &z));
    PROVERI_JEDNAKO(0, z.neslaganja);
    PROVERI(!Izvestaj_Prolazi(&z));
    char tekst[4096];
    const char* red = ProcitajIspis(&z, 0, tekst, sizeof(tekst));
    PROVERI(red != nullptr &&
            strcmp(red, "Provera: odobreno + odbijeno = poslato (0 + 0 = 0), "
                        "registrovano 0 od 1, neposlato 2, izgubljenih 0, duplikata 0: NE") == 0);

    // Registrovan, ali je posle prekida veze ostao jedan neposlat zahtev.
    ZapisZahteva deo[2] = {Zapis(1, IshodZahteva::ODOBREN, 10), {}};
    Uredjaj v = NapraviUredjaj(1001, &pod, deo);
    v.stat.registracija = 1;
    v.stat.poslato = 1;
    v.stat.odobreno = 1;
    v.stat.neposlato = 1;
    PROVERI(Izvestaj_Saberi(&v, 1, &z));
    PROVERI_JEDNAKO(0, z.neslaganja);
    PROVERI(!Izvestaj_Prolazi(&z));

    // Jedan od dva uređaja se nije registrovao, a drugi je uredno završio.
    Uredjaj dva[2] = {NapraviUredjaj(1002, &pod, deo), NapraviUredjaj(1003, &pod, zapisi)};
    ZapisZahteva pun[2] = {Zapis(1, IshodZahteva::ODOBREN, 10), Zapis(2, IshodZahteva::ODBIJEN, 20)};
    dva[0].zapisi = pun;
    dva[0].stat.registracija = 1;
    dva[0].stat.poslato = 2;
    dva[0].stat.odobreno = 1;
    dva[0].stat.odbijeno = 1;
    dva[1].stat.neposlato = 2;
    PROVERI(Izvestaj_Saberi(dva, 2, &z));
    PROVERI_JEDNAKO(1, z.registrovanih);
    PROVERI(!Izvestaj_Prolazi(&z));
    PROVERI(Izvestaj_Saberi(dva, 1, &z));
    PROVERI(Izvestaj_Prolazi(&z));

    // Prazan zbir (n = 0) nije prošao test.
    PROVERI(Izvestaj_Saberi(dva, 0, &z));
    PROVERI(!Izvestaj_Prolazi(&z));
}

/// Oba kruga čuvaju redosled uređaja, preskaču neposlate i dele jedno zaglavlje.
TEST(Izvestaj_CsvDvaKruga)
{
    PrivremeniFajl csv;
    PROVERI(csv.putanja[0] != '\0');
    UredjajPodesavanja pod = {};
    pod.zahteva = 2;
    ZapisZahteva prvi[] = {Zapis(1, IshodZahteva::ODOBREN, 2300), {}};
    prvi[0].snaga = 4500;
    prvi[0].poslat_ms = 5000000000ull;
    prvi[0].odgovor_ms = 5000000002ull;
    prvi[0].kraj_ms = 5000000012ull;
    prvi[0].opozvan = true;
    ZapisZahteva drugi[] = {{}, Zapis(2, IshodZahteva::IZGUBLJEN, 0, Razlog::ROK)};
    drugi[1].snaga = 7000;
    drugi[1].poslat_ms = 102;
    drugi[1].odgovor_ms = 5600;
    drugi[1].zakasneo = true;
    Uredjaj u[] = {NapraviUredjaj(1010, &pod, prvi), NapraviUredjaj(1000, &pod, drugi)};
    const char* redovi[] = {
        "krug,uredjaj,req_id,snaga_w,ishod,razlog,poslat_ms,odgovor_ms,kraj_ms,kasnjenje_us,zakasneo,opozvan\n",
        "1,1010,1,4500,ODOBREN,OK,5000000000,5000000002,5000000012,2300,0,1\n",
        "1,1000,2,7000,IZGUBLJEN,ROK,102,5600,0,0,1,0\n",
        "2,1010,1,4500,ODOBREN,OK,5000000000,5000000002,5000000012,2300,0,1\n",
        "2,1000,2,7000,IZGUBLJEN,ROK,102,5600,0,0,1,0\n"
    };
    for (uint32_t krug = 1; krug <= 2; ++krug) {
        PROVERI(Izvestaj_UpisiCsv(csv.putanja, krug, u, 2, krug == 2));
        PROVERI(fopen_s(&csv.f, csv.putanja, "r") == 0);
        char red[256];
        for (uint32_t i = 0; i < 1 + 2 * krug; ++i) {
            PROVERI(fgets(red, static_cast<int>(sizeof(red)), csv.f) != nullptr);
            PROVERI(strcmp(red, redovi[i]) == 0);
        }
        PROVERI(fgets(red, static_cast<int>(sizeof(red)), csv.f) == nullptr);
        PROVERI(feof(csv.f) && !ferror(csv.f));
        fclose(csv.f);
        csv.f = nullptr;
    }
    // Tekući direktorijum se ne može otvoriti kao izlazni fajl.
    PROVERI(!Izvestaj_UpisiCsv(".", 1, u, 2, false));
}
