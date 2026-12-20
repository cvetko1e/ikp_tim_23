#include "platforma.h"

#include "izvestaj.h"
#include "putanja.h"
#include "test_okvir.h"
#include "trag.h"

#include <string.h>

// Spajanje CSV-a Potrošača sa tragovima čvorova (A7). Stablo u testovima: uređaj 1000 → region 5
// → međučvor 3 → koren 1 → Izvor.

namespace {

constexpr uint32_t UREDJAJ = 1000;
constexpr uint32_t ULAZ    = 5;
constexpr uint32_t SREDINA = 3;
constexpr uint32_t KOREN   = 1;

/// Skup koji se oslobađa i kada PROVERI prekine test.
struct TestPutanje {
    Putanje p;
    bool    ok;

    TestPutanje() { ok = Putanje_Inicijalizuj(&p, KOREN); }
    ~TestPutanje() { Putanje_Oslobodi(&p); }
    TestPutanje(const TestPutanje&) = delete;
    TestPutanje& operator=(const TestPutanje&) = delete;

    /// Odobren zapis: čvor je odlučio u trenutku `vreme`.
    bool Cvor(uint32_t cvor, uint32_t posiljalac, uint32_t req_id, uint64_t vreme, uint32_t up,
              bool cekao = false, Razlog razlog = Razlog::OK)
    {
        const ZapisCvora z = {vreme, cvor, posiljalac, req_id, 10000, razlog, up, cekao, up, 0};
        return Putanje_DodajZapis(&p, &z);
    }

    /// Zahtev uređaja poslat u 100, sa odgovorom u 200.
    bool Zahtev(uint32_t req_id, IshodZahteva ishod = IshodZahteva::ODOBREN,
                Razlog razlog = Razlog::OK, uint32_t us = 1000)
    {
        ZahtevUredjaja z = {};
        z.krug = 1;
        z.uredjaj = UREDJAJ;
        z.req_id = req_id;
        z.snaga = 10000;
        z.ishod = ishod;
        z.razlog = razlog;
        z.poslat_ms = 100;
        z.odgovor_ms = ishod == IshodZahteva::ODOBREN || ishod == IshodZahteva::ODBIJEN ? 200 : 0;
        z.kasnjenje_us = us;
        return Putanje_DodajZahtev(&p, &z);
    }

    GrupaPutanje Grupa(uint32_t i) const { return p.zahtevi[i].grupa; }
};

/// Fajl u tekućem direktorijumu koji se briše na kraju testa.
struct TestFajl {
    char putanja[MAX_PATH] = {};

    TestFajl()
    {
        if (GetTempFileNameA(".", "put", 0, putanja) == 0) {
            putanja[0] = '\0';
        }
    }
    ~TestFajl()
    {
        if (putanja[0] != '\0') remove(putanja);
    }
    TestFajl(const TestFajl&) = delete;
    TestFajl& operator=(const TestFajl&) = delete;

    bool Upisi(const char* tekst) const
    {
        FILE* f = nullptr;
        if (fopen_s(&f, putanja, "w") != 0) {
            return false;
        }
        const bool ok = fputs(tekst, f) >= 0;
        return fclose(f) == 0 && ok;
    }

    /// Sadržaj celog fajla (najviše kap - 1 znakova).
    bool Procitaj(char* tekst, size_t kap) const
    {
        FILE* f = nullptr;
        if (fopen_s(&f, putanja, "r") != 0) {
            return false;
        }
        const size_t n = fread(tekst, 1, kap - 1, f);
        tekst[n] = '\0';
        return fclose(f) == 0;
    }
};

}  // namespace

/// Grupa zavisi od toga ko je poslednji odlučio: ulazni čvor, međučvor, koren ili Izvor.
TEST(Putanja_GrupePoNivou)
{
    TestPutanje t;
    PROVERI(t.ok);
    // 1: lokalno. 2: do međučvora. 3: do korena. 4: do Izvora.
    PROVERI(t.Cvor(ULAZ, UREDJAJ, 1, 150, 0) && t.Zahtev(1));
    PROVERI(t.Cvor(ULAZ, UREDJAJ, 2, 160, 11, true) && t.Cvor(SREDINA, ULAZ, 11, 155, 0) &&
            t.Zahtev(2));
    PROVERI(t.Cvor(ULAZ, UREDJAJ, 3, 160, 12, true) && t.Cvor(SREDINA, ULAZ, 12, 158, 21, true) &&
            t.Cvor(KOREN, SREDINA, 21, 155, 0) && t.Zahtev(3));
    PROVERI(t.Cvor(ULAZ, UREDJAJ, 4, 160, 13, true) && t.Cvor(SREDINA, ULAZ, 13, 158, 22, true) &&
            t.Cvor(KOREN, SREDINA, 22, 155, 31, true) && t.Zahtev(4));
    PROVERI(Putanje_Odredi(&t.p) == nullptr);

    PROVERI(t.Grupa(0) == GrupaPutanje::LOKALNO);
    PROVERI(t.Grupa(1) == GrupaPutanje::MEDJUCVOR);
    PROVERI(t.Grupa(2) == GrupaPutanje::KOREN);
    PROVERI(t.Grupa(3) == GrupaPutanje::IZVOR);
    for (uint32_t i = 0; i < 4; ++i) {
        PROVERI_JEDNAKO(i < 3 ? i + 1 : 3, t.p.zahtevi[i].dubina);
        PROVERI_JEDNAKO(ULAZ, Putanje_UlazniCvor(&t.p, &t.p.zahtevi[i]));
    }
}

/// Uređaj direktno na korenu: odobrenje iz H je lokalno, a uz upit je od Izvora.
TEST(Putanja_KorenJeUlazniCvor)
{
    TestPutanje t;
    PROVERI(t.Cvor(KOREN, UREDJAJ, 1, 150, 0) && t.Zahtev(1));
    PROVERI(t.Cvor(KOREN, UREDJAJ, 2, 150, 7, true) && t.Zahtev(2));
    PROVERI(Putanje_Odredi(&t.p) == nullptr);
    PROVERI(t.Grupa(0) == GrupaPutanje::LOKALNO);
    PROVERI(t.Grupa(1) == GrupaPutanje::IZVOR);
}

/// Zahtev koji je čekao bez svog upita je posebna grupa, na bilo kom nivou.
TEST(Putanja_PokrivenRanijimUpitom)
{
    TestPutanje t;
    PROVERI(t.Cvor(ULAZ, UREDJAJ, 1, 150, 0, true) && t.Zahtev(1));
    PROVERI(t.Cvor(ULAZ, UREDJAJ, 2, 160, 11, true) && t.Cvor(KOREN, ULAZ, 11, 155, 0, true) &&
            t.Zahtev(2));
    PROVERI(Putanje_Odredi(&t.p) == nullptr);
    PROVERI(t.Grupa(0) == GrupaPutanje::POKRIVEN);
    PROVERI(t.Grupa(1) == GrupaPutanje::POKRIVEN);
}

/// Bez svih zapisa, uz odbijen upit ili uz vremena koja se ne slažu putanja nije dokazana.
TEST(Putanja_NijeDokazana)
{
    TestPutanje t;
    PROVERI(t.Zahtev(1));                                                  // nema ulaznog zapisa
    PROVERI(t.Cvor(ULAZ, UREDJAJ, 2, 160, 11, true) && t.Zahtev(2));       // nema roditelja
    PROVERI(t.Cvor(ULAZ, UREDJAJ, 3, 160, 12, true) &&                     // upit odbijen
            t.Cvor(KOREN, ULAZ, 12, 155, 0, false, Razlog::BUDZET) && t.Zahtev(3));
    PROVERI(t.Cvor(ULAZ, UREDJAJ, 4, 160, 13, true) &&                     // roditelj posle deteta
            t.Cvor(KOREN, ULAZ, 13, 161, 0) && t.Zahtev(4));
    PROVERI(t.Cvor(ULAZ, UREDJAJ, 5, 201, 0) && t.Zahtev(5));              // posle odgovora
    PROVERI(t.Cvor(ULAZ, UREDJAJ, 6, 99, 0) && t.Zahtev(6));               // pre slanja
    PROVERI(t.Cvor(ULAZ, UREDJAJ, 7, 150, 0, false, Razlog::ROK) && t.Zahtev(7));
    PROVERI(t.Cvor(ULAZ, UREDJAJ, 8, 150, 0) && t.Zahtev(8));
    t.p.zahtevi[7].snaga = 9999;                                           // druga snaga
    PROVERI(Putanje_Odredi(&t.p) == nullptr);
    for (uint32_t i = 0; i < t.p.br_zahteva; ++i) {
        PROVERI(t.Grupa(i) == GrupaPutanje::BEZ_PUTANJE);
    }
    PROVERI_JEDNAKO(8, Putanje_Broj(&t.p, GrupaPutanje::BEZ_PUTANJE, 0));

    // Granice intervala su uključene: GetTickCount64 se menja tek na oko 16 ms.
    PROVERI(t.Cvor(ULAZ, UREDJAJ, 9, 200, 14, true) && t.Cvor(KOREN, ULAZ, 14, 200, 0) &&
            t.Zahtev(9));
    PROVERI(t.Cvor(ULAZ, UREDJAJ, 10, 100, 0) && t.Zahtev(10));
    PROVERI(Putanje_Odredi(&t.p) == nullptr);
    PROVERI(t.Grupa(8) == GrupaPutanje::KOREN);
    PROVERI(t.Grupa(9) == GrupaPutanje::LOKALNO);
}

/// Ista vremena i pozitivne odluke nisu dokaz da je dete dobilo snagu baš iz tog odgovora.
TEST(Putanja_OdobrenIzDrugeSnage)
{
    TestPutanje t;
    PROVERI(t.Cvor(ULAZ, UREDJAJ, 1, 150, 11, true) && t.Cvor(KOREN, ULAZ, 11, 150, 0));
    PROVERI(t.Zahtev(1));
    t.p.zapisi[0].odgovor_req_id = 0;  // RELEASE
    PROVERI(Putanje_Odredi(&t.p) == nullptr);
    PROVERI(t.Grupa(0) == GrupaPutanje::DRUGA_SNAGA);
    PROVERI(!Putanje_CiljDostignut(&t.p, GrupaPutanje::KOREN, 1));
    t.p.zapisi[0].odgovor_req_id = 10;  // odgovor na drugi upit
    PROVERI(Putanje_Odredi(&t.p) == nullptr);
    PROVERI(t.Grupa(0) == GrupaPutanje::DRUGA_SNAGA);
    t.p.zapisi[0].odgovor_req_id = 11;
    PROVERI(Putanje_Odredi(&t.p) == nullptr);
    PROVERI(t.Grupa(0) == GrupaPutanje::KOREN);

    // Važi na svakom nivou, pa i kada koren nije čekao odgovor Izvora.
    PROVERI(t.Cvor(ULAZ, UREDJAJ, 2, 150, 12, true) && t.Cvor(KOREN, ULAZ, 12, 150, 31, true));
    PROVERI(t.Zahtev(2));
    t.p.zapisi[3].odgovor_req_id = 0;
    // Roditelj je odlučio tek posle deteta, ili je upit odbio: snaga svejedno nije od njega.
    PROVERI(t.Cvor(ULAZ, UREDJAJ, 3, 150, 13, true) && t.Cvor(KOREN, ULAZ, 13, 160, 0));
    PROVERI(t.Zahtev(3));
    t.p.zapisi[4].odgovor_req_id = 0;
    PROVERI(t.Cvor(ULAZ, UREDJAJ, 4, 150, 14, true) &&
            t.Cvor(KOREN, ULAZ, 14, 140, 0, false, Razlog::BUDZET) && t.Zahtev(4));
    t.p.zapisi[6].odgovor_req_id = 0;
    PROVERI(Putanje_Odredi(&t.p) == nullptr);
    for (uint32_t i = 1; i < 4; ++i) {
        PROVERI(t.Grupa(i) == GrupaPutanje::DRUGA_SNAGA);
    }
}

/// Stari trag nema odgovor_req_id: lokalna odobrenja važe, a za poslat upit nema dokaza.
TEST(Putanja_StariFormatTraga)
{
    TestFajl f;
    PROVERI(f.Upisi("vreme_ms,cvor,posiljalac,req_id,snaga_w,odluka,razlog,up_req_id,cekao\n"
                    "150,5,1000,1,10000,odobreno,OK,0,0\n"
                    "150,5,1000,2,10000,odobreno,OK,11,1\n"
                    "150,1,5,11,10000,odobreno,OK,0,0\n"));
    TestPutanje t;
    char greska[400] = "";
    PROVERI(Putanje_UcitajTrag(&t.p, f.putanja, greska, sizeof(greska)));
    PROVERI(t.p.stari_trag);
    PROVERI(t.Zahtev(1) && t.Zahtev(2));
    PROVERI(Putanje_Odredi(&t.p) == nullptr);
    PROVERI(t.Grupa(0) == GrupaPutanje::LOKALNO);
    PROVERI(t.Grupa(1) == GrupaPutanje::BEZ_PUTANJE);

    // Nov trag mora da ima i poslednju kolonu u svakom redu.
    PROVERI(f.Upisi("vreme_ms,cvor,posiljalac,req_id,snaga_w,odluka,razlog,up_req_id,cekao,"
                    "odgovor_req_id\n150,5,1000,1,10000,odobreno,OK,0,0\n"));
    PROVERI(!Putanje_UcitajTrag(&t.p, f.putanja, greska, sizeof(greska)));
    PROVERI(strstr(greska, "red 2: pogresan broj polja") != nullptr);
}

/// Neusklađen red Potrošača se odbija, umesto da uđe u merenje.
TEST(Putanja_NeuskladjenRedPotrosaca)
{
    const char* redovi[] = {
        "1,1000,1,10000,ODOBREN,BUDZET,100,200,300,500,0,0\n",
        "1,1000,1,10000,ODBIJEN,OK,100,200,0,500,0,0\n",
        "1,1000,1,10000,ODOBREN,OK,100,0,0,500,0,0\n",
        "1,1000,1,10000,ODOBREN,OK,100,99,300,500,0,0\n",
        "1,1000,1,10000,CEKA,OK,100,0,0,0,0,0\n",
        "1,1000,1,10000,ODOBREN,OK,100,200,x,500,0,0\n",
        "1,1000,1,10000,ODOBREN,OK,100,200,300,500,2,0\n",
    };
    TestFajl f;
    char greska[400];
    for (const char* red : redovi) {
        char tekst[512];
        snprintf(tekst, sizeof(tekst),
                 "krug,uredjaj,req_id,snaga_w,ishod,razlog,poslat_ms,odgovor_ms,kraj_ms,"
                 "kasnjenje_us,zakasneo,opozvan\n%s", red);
        PROVERI(f.Upisi(tekst));
        TestPutanje t;
        PROVERI(!Putanje_UcitajPotrosac(&t.p, f.putanja, greska, sizeof(greska)));
        PROVERI(strstr(greska, "red 2: ne") != nullptr);
        PROVERI_JEDNAKO(0, t.p.br_zahteva);
    }
}

/// Neodobreni zahtevi imaju svoje grupe, a njihov trag se i dalje vidi.
TEST(Putanja_NeodobreniZahtevi)
{
    TestPutanje t;
    PROVERI(t.Cvor(ULAZ, UREDJAJ, 1, 160, 11, true, Razlog::ODOZGO) &&
            t.Cvor(KOREN, ULAZ, 11, 155, 0, false, Razlog::BUDZET) &&
            t.Zahtev(1, IshodZahteva::ODBIJEN, Razlog::ODOZGO));
    // Ulazni čvor je odustao zbog roka pre nego što je koren odlučio.
    PROVERI(t.Cvor(ULAZ, UREDJAJ, 2, 160, 12, true, Razlog::ROK) && t.Cvor(KOREN, ULAZ, 12, 190, 0) &&
            t.Zahtev(2, IshodZahteva::ODBIJEN, Razlog::ROK));
    PROVERI(t.Zahtev(3, IshodZahteva::IZGUBLJEN));
    PROVERI(t.Zahtev(4, IshodZahteva::PREKINUT));
    PROVERI(Putanje_Odredi(&t.p) == nullptr);
    PROVERI(t.Grupa(0) == GrupaPutanje::ODBIJEN);
    PROVERI(t.Grupa(1) == GrupaPutanje::ISTEKAO);
    PROVERI(t.Grupa(2) == GrupaPutanje::IZGUBLJEN);
    PROVERI(t.Grupa(3) == GrupaPutanje::PREKINUT);
    PROVERI_JEDNAKO(2, t.p.zahtevi[0].dubina);
    PROVERI_JEDNAKO(2, t.p.zahtevi[1].dubina);
}

/// U svakom krugu uređaj broji req_id od 1, pa se zapisi sa istim ključem razlikuju po vremenu.
TEST(Putanja_IstiKljucURaznimKrugovima)
{
    TestPutanje t;
    PROVERI(t.Cvor(ULAZ, UREDJAJ, 1, 150, 0) && t.Zahtev(1));
    PROVERI(t.Cvor(ULAZ, UREDJAJ, 1, 1150, 11, true) && t.Cvor(KOREN, ULAZ, 11, 1140, 0) &&
            t.Zahtev(1));
    t.p.zahtevi[1].krug = 2;
    t.p.zahtevi[1].poslat_ms = 1100;
    t.p.zahtevi[1].odgovor_ms = 1200;
    PROVERI(Putanje_Odredi(&t.p) == nullptr);
    PROVERI(t.Grupa(0) == GrupaPutanje::LOKALNO);
    PROVERI(t.Grupa(1) == GrupaPutanje::KOREN);

    // Dva zapisa u istom intervalu (npr. isti fajl učitan dvaput): ne zna se koji je pravi.
    PROVERI(t.Cvor(ULAZ, UREDJAJ, 1, 151, 0));
    PROVERI(Putanje_Odredi(&t.p) == nullptr);
    PROVERI(t.Grupa(0) == GrupaPutanje::BEZ_PUTANJE);
    PROVERI(t.Grupa(1) == GrupaPutanje::KOREN);
}

/// Prekinut prvi krug ne sme preuzeti jedini trag sledećeg, čak ni uz obrnut red CSV-ova.
TEST(Putanja_PrekinutPaPonovljen)
{
    TestPutanje t;
    PROVERI(t.Cvor(ULAZ, UREDJAJ, 1, 1150, 0));
    PROVERI(t.Zahtev(1) && t.Zahtev(1, IshodZahteva::PREKINUT));
    t.p.zahtevi[0].krug = 2;
    t.p.zahtevi[0].poslat_ms = 1100;
    t.p.zahtevi[0].odgovor_ms = 1200;
    PROVERI(Putanje_Odredi(&t.p) == nullptr);
    PROVERI(t.Grupa(0) == GrupaPutanje::LOKALNO);
    PROVERI(t.Grupa(1) == GrupaPutanje::PREKINUT);
    PROVERI_JEDNAKO(0, t.p.zahtevi[1].dubina);
    t.p.zahtevi[1].ishod = IshodZahteva::IZGUBLJEN;
    PROVERI(Putanje_Odredi(&t.p) == nullptr);
    PROVERI_JEDNAKO(0, t.p.zahtevi[1].dubina);
}

/// Preklapanje ulaznih CSV-ova ne sme da uveća broj uzoraka.
TEST(Putanja_DupliZahtev)
{
    TestPutanje t;
    PROVERI(t.Cvor(ULAZ, UREDJAJ, 1, 150, 0) && t.Zahtev(1) && t.Zahtev(1));
    PROVERI(Putanje_Odredi(&t.p) != nullptr);
    t.p.zahtevi[1].krug = 2;
    PROVERI(Putanje_Odredi(&t.p) == nullptr);
    PROVERI(!Putanje_CiljDostignut(&t.p, GrupaPutanje::LOKALNO, 1));
}

/// Lanac duži od PUTANJA_NAJVISE_CVOROVA i petlja u pogrešnim podacima ne smeju da smetaju.
TEST(Putanja_NajvecaDubina)
{
    TestPutanje t;
    const uint32_t n = PUTANJA_NAJVISE_CVOROVA;
    for (uint32_t i = 0; i < n; ++i) {  // čvorovi n, n-1, ..., 1
        PROVERI(t.Cvor(n - i, i == 0 ? UREDJAJ : n - i + 1, 1, 150, i + 1 < n ? 1 : 0, true));
    }
    PROVERI(t.Zahtev(1));
    PROVERI(t.Cvor(ULAZ, UREDJAJ, 2, 150, 9, true) && t.Cvor(SREDINA, ULAZ, 9, 150, 9, true) &&
            t.Cvor(ULAZ, SREDINA, 9, 150, 9, true) && t.Zahtev(2));
    PROVERI(Putanje_Odredi(&t.p) == nullptr);
    PROVERI_JEDNAKO(n, t.p.zahtevi[0].dubina);
    PROVERI(t.Grupa(0) == GrupaPutanje::POKRIVEN);
    PROVERI(t.Grupa(1) == GrupaPutanje::BEZ_PUTANJE);
}

/// Cilj važi po ulaznom agregatoru, pa velika grupa na jednom ne prikriva praznu na drugom.
TEST(Putanja_CiljPoUlaznomAgregatoru)
{
    TestPutanje t;
    PROVERI(!Putanje_CiljDostignut(&t.p, GrupaPutanje::LOKALNO, 1));
    PROVERI(t.Cvor(ULAZ, UREDJAJ, 1, 150, 0) && t.Zahtev(1));
    PROVERI(t.Cvor(ULAZ, UREDJAJ, 2, 150, 0) && t.Zahtev(2));
    PROVERI(Putanje_Odredi(&t.p) == nullptr);
    PROVERI(Putanje_CiljDostignut(&t.p, GrupaPutanje::LOKALNO, 2));
    PROVERI(!Putanje_CiljDostignut(&t.p, GrupaPutanje::LOKALNO, 3));
    PROVERI(!Putanje_CiljDostignut(&t.p, GrupaPutanje::KOREN, 1));

    PROVERI(t.Cvor(SREDINA, UREDJAJ, 3, 150, 0) && t.Zahtev(3));
    PROVERI(Putanje_Odredi(&t.p) == nullptr);
    PROVERI(Putanje_CiljDostignut(&t.p, GrupaPutanje::LOKALNO, 1));
    PROVERI(!Putanje_CiljDostignut(&t.p, GrupaPutanje::LOKALNO, 2));
    PROVERI_JEDNAKO(1, Putanje_Broj(&t.p, GrupaPutanje::LOKALNO, SREDINA));

    // Odbijen zahtev bez zapisa ne smeta, a odobren znači da trag ulaznog čvora nije potpun.
    PROVERI(t.Zahtev(4, IshodZahteva::ODBIJEN, Razlog::BUDZET));
    PROVERI(Putanje_Odredi(&t.p) == nullptr);
    PROVERI(Putanje_CiljDostignut(&t.p, GrupaPutanje::LOKALNO, 1));
    PROVERI(t.Zahtev(5));
    PROVERI(Putanje_Odredi(&t.p) == nullptr);
    PROVERI(!Putanje_CiljDostignut(&t.p, GrupaPutanje::LOKALNO, 1));
}

/// Čita fajlove koje stvarno pišu Trag_Sacuvaj i Izvestaj_UpisiCsv, pa promena formata na jednoj
/// strani obara ovaj test.
TEST(Putanja_FajloviAgregatoraIPotrosaca)
{
    Trag ulazni;
    Trag korena;
    PROVERI(Trag_Inicijalizuj(&ulazni, 4) && Trag_Inicijalizuj(&korena, 4));
    const ZapisTraga u1 = {150, UREDJAJ, 1, 10000, Razlog::OK, true, 11, 11};
    const ZapisTraga u2 = {170, UREDJAJ, 2, 20000, Razlog::BUDZET, false, 0, 0};
    const ZapisTraga k1 = {140, ULAZ, 11, 10000, Razlog::OK, false, 0, 0};
    Trag_Dodaj(&ulazni, &u1);
    Trag_Dodaj(&ulazni, &u2);
    Trag_Dodaj(&korena, &k1);
    TestFajl f_ulazni;
    TestFajl f_korena;
    TestFajl f_potrosac;
    const bool tragovi = Trag_Sacuvaj(&ulazni, ULAZ, f_ulazni.putanja) &&
                         Trag_Sacuvaj(&korena, KOREN, f_korena.putanja);
    Trag_Oslobodi(&ulazni);
    Trag_Oslobodi(&korena);
    PROVERI(tragovi);

    ZapisZahteva zapisi[2] = {};
    zapisi[0].req_id = 1;
    zapisi[0].snaga = 10000;
    zapisi[0].ishod = IshodZahteva::ODOBREN;
    zapisi[0].poslat_ms = 130;
    zapisi[0].odgovor_ms = 160;
    zapisi[0].kasnjenje_us = 1234;
    zapisi[1].req_id = 2;
    zapisi[1].snaga = 20000;
    zapisi[1].ishod = IshodZahteva::ODBIJEN;
    zapisi[1].razlog = Razlog::BUDZET;
    zapisi[1].poslat_ms = 165;
    zapisi[1].odgovor_ms = 171;
    UredjajPodesavanja pod = {};
    pod.zahteva = 2;
    Uredjaj uredjaj;
    memset(&uredjaj, 0, sizeof(uredjaj));
    uredjaj.id = UREDJAJ;
    uredjaj.pod = &pod;
    uredjaj.zapisi = zapisi;
    PROVERI(Izvestaj_UpisiCsv(f_potrosac.putanja, 1, &uredjaj, 1, false));

    TestPutanje t;
    char greska[400] = "";
    PROVERI(Putanje_UcitajPotrosac(&t.p, f_potrosac.putanja, greska, sizeof(greska)));
    PROVERI(Putanje_UcitajTrag(&t.p, f_ulazni.putanja, greska, sizeof(greska)));
    PROVERI(Putanje_UcitajTrag(&t.p, f_korena.putanja, greska, sizeof(greska)));
    PROVERI_JEDNAKO(2, t.p.br_zahteva);
    PROVERI_JEDNAKO(3, t.p.br_zapisa);
    PROVERI(Putanje_Odredi(&t.p) == nullptr);
    PROVERI(t.Grupa(0) == GrupaPutanje::KOREN);
    PROVERI(t.Grupa(1) == GrupaPutanje::ODBIJEN);

    TestFajl f_izlaz;
    char tekst[2048];
    PROVERI(Putanje_UpisiCsv(&t.p, f_izlaz.putanja) && f_izlaz.Procitaj(tekst, sizeof(tekst)));
    PROVERI(strcmp(tekst,
                   "krug,uredjaj,req_id,snaga_w,ishod,razlog,kasnjenje_us,grupa,dubina,putanja\n"
                   "1,1000,1,10000,ODOBREN,OK,1234,koren,2,5>1\n"
                   "1,1000,2,20000,ODBIJEN,BUDZET,0,odbijen,1,5\n") == 0);
}

/// Pogrešan fajl se odbija, a poruka kaže koji je red i zašto.
TEST(Putanja_NeispravanFajl)
{
    const char zaglavlje[] = "vreme_ms,cvor,posiljalac,req_id,snaga_w,odluka,razlog,up_req_id,cekao\n";
    struct {
        const char* red;
        const char* poruka;
    } slucajevi[] = {
        {"1,2,3,4,5,odobreno,OK,0\n", "red 2: pogresan broj polja"},
        {"1,2,3,4,5,odobreno,OK,0,0,0\n", "red 2: pogresan broj polja"},
        {"1,2,3,4,5,odobreno,OK,0,0,1,2,3,4,5\n", "red 2: pogresan broj polja"},
        {"1,2,x,4,5,odobreno,OK,0,0\n", "red 2: neispravan broj"},
        {"1,2,4294967296,4,5,odobreno,OK,0,0\n", "red 2: neispravan broj"},
        {"18446744073709551616,2,3,4,5,odobreno,OK,0,0\n", "red 2: neispravan broj"},
        {",2,3,4,5,odobreno,OK,0,0\n", "red 2: neispravan broj"},
        {"1,2,3,4,5,odobreno,OK,0,2\n", "red 2: neispravan broj"},
        {"1,2,3,4,5,odbijeno,NESTO,0,0\n", "red 2: nepoznat razlog"},
        {"1,2,3,4,5,odobreno,ROK,0,0\n", "red 2: odluka i razlog se ne slazu"},
    };
    TestFajl f;
    char greska[400];
    for (const auto& s : slucajevi) {
        char tekst[512];
        snprintf(tekst, sizeof(tekst), "%s%s", zaglavlje, s.red);
        PROVERI(f.Upisi(tekst));
        TestPutanje t;
        PROVERI(!Putanje_UcitajTrag(&t.p, f.putanja, greska, sizeof(greska)));
        PROVERI(strstr(greska, s.poruka) != nullptr);
        PROVERI_JEDNAKO(0, t.p.br_zapisa);
    }

    TestPutanje t;
    PROVERI(f.Upisi(""));
    PROVERI(!Putanje_UcitajTrag(&t.p, f.putanja, greska, sizeof(greska)));
    PROVERI(strstr(greska, "fajl je prazan") != nullptr);
    PROVERI(f.Upisi(zaglavlje));
    PROVERI(Putanje_UcitajTrag(&t.p, f.putanja, greska, sizeof(greska)));  // čvor bez zahteva
    PROVERI(!Putanje_UcitajPotrosac(&t.p, f.putanja, greska, sizeof(greska)));
    PROVERI(strstr(greska, "red 1: neocekivano zaglavlje") != nullptr);
    PROVERI(!Putanje_UcitajTrag(&t.p, "nema_tog_fajla.csv", greska, sizeof(greska)));
    PROVERI(strstr(greska, "ne moze da se otvori") != nullptr);
}

/// Izveštaj po grupama i trag jednog zahteva kroz sve nivoe.
TEST(Putanja_IzvestajITragZahteva)
{
    TestPutanje t;
    for (uint32_t i = 1; i <= 100; ++i) {  // kašnjenja 1–100 ms, obrnutim redom
        PROVERI(t.Cvor(ULAZ, UREDJAJ, i, 160, i, true) && t.Cvor(KOREN, ULAZ, i, 150, i, true) &&
                t.Zahtev(i, IshodZahteva::ODOBREN, Razlog::OK, (101 - i) * 1000));
    }
    PROVERI(Putanje_Odredi(&t.p) == nullptr);

    TestFajl f;
    FILE* izlaz = nullptr;
    PROVERI(fopen_s(&izlaz, f.putanja, "w") == 0);
    const bool ispisan = Putanje_IspisiIzvestaj(izlaz, &t.p);
    const uint32_t nadjeno = Putanje_IspisiZahtev(izlaz, &t.p, UREDJAJ, 7);
    const uint32_t nepostojecih = Putanje_IspisiZahtev(izlaz, &t.p, UREDJAJ, 101);
    PROVERI(fclose(izlaz) == 0);
    PROVERI(ispisan);
    PROVERI_JEDNAKO(1, nadjeno);
    PROVERI_JEDNAKO(0, nepostojecih);

    char tekst[4096];
    PROVERI(f.Procitaj(tekst, sizeof(tekst)));
    PROVERI(strstr(tekst, "5        izvor             2      100     50.000     95.000     99.000"
                          "    100.000\n") != nullptr);
    PROVERI(strstr(tekst, "req_id 7: 10.000 kW, ODOBREN (OK), grupa izvor, 94.000 ms") != nullptr);
    PROVERI(strstr(tekst, "Upit 7 korena odobrio je Izvor.") != nullptr);
}

/// Obim stress testa: 10.000 zahteva kroz tri nivoa.
TEST(Putanja_DesetHiljadaZahteva)
{
    TestPutanje t;
    for (uint32_t i = 1; i <= 10000; ++i) {
        PROVERI(t.Cvor(KOREN, SREDINA, i, 120, 0) && t.Cvor(SREDINA, ULAZ, i, 130, i, true) &&
                t.Cvor(ULAZ, UREDJAJ, i, 140, i, true) && t.Zahtev(i));
    }
    PROVERI(Putanje_Odredi(&t.p) == nullptr);
    PROVERI_JEDNAKO(10000, Putanje_Broj(&t.p, GrupaPutanje::KOREN, ULAZ));
    PROVERI(Putanje_CiljDostignut(&t.p, GrupaPutanje::KOREN, 10000));
}
