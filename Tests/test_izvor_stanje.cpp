#include "platforma.h"

#include "izvor_stanje.h"
#include "konstante.h"
#include "test_okvir.h"

#include <string.h>

// Vreme se zadaje kao broj, pa testovi ne čekaju stvarne sekunde.
static const uint64_t T0 = 1000000;
static const SnagaW   UKUPNO = 100000;

/// Stanje Izvora koje se oslobađa i kada PROVERI prekine test.
struct ProbniIzvor {
    IzvorStanje s;
    Poruka      odgovor;
    bool        ok;

    explicit ProbniIzvor(SnagaW ukupno = UKUPNO) : ok(IzvorStanje_Inicijalizuj(&s, ukupno))
    {
        odgovor = Poruka_Napravi(TipPoruke::NEPOZNATA);
    }
    ~ProbniIzvor() { IzvorStanje_Oslobodi(&s); }
    ProbniIzvor(const ProbniIzvor&) = delete;
    ProbniIzvor& operator=(const ProbniIzvor&) = delete;

    IzvorIshod Registruj(Uloga uloga, uint32_t id)
    {
        Poruka p = Poruka_Napravi(TipPoruke::REGISTER);
        p.telo.reg.tip_klijenta = uloga;
        p.telo.reg.id = id;
        return IzvorStanje_Registruj(&s, &p, &odgovor);
    }
    IzvorIshod Trazi(uint32_t req_id, SnagaW snaga, uint64_t sada = T0, uint32_t rok_ms = 5000)
    {
        Poruka p = Poruka_Napravi(TipPoruke::POWER_REQ);
        p.vreme_prijema_ms = T0;
        p.telo.req = {req_id, snaga, rok_ms};
        return IzvorStanje_Obradi(&s, &p, sada, &odgovor);
    }
    IzvorIshod Vrati(uint32_t req_id, SnagaW snaga)
    {
        Poruka p = Poruka_Napravi(TipPoruke::RELEASE);
        p.telo.rel = {req_id, snaga};
        return IzvorStanje_Obradi(&s, &p, T0, &odgovor);
    }
    IzvorIshod Status(uint32_t id, uint32_t parent_id, SnagaW H = 0)
    {
        Poruka p = Poruka_Napravi(TipPoruke::STATUS);
        p.telo.status.id = id;
        p.telo.status.parent_id = parent_id;
        p.telo.status.H = H;
        return IzvorStanje_Obradi(&s, &p, T0, &odgovor);
    }
    /// Da li poslednji odgovor odgovara na `req_id` sa datim razlogom i iznosom.
    bool Odgovor(uint32_t req_id, Razlog razlog, SnagaW snaga) const
    {
        const TeloPowerResp& r = odgovor.telo.resp;
        return odgovor.tip == TipPoruke::POWER_RESP && r.req_id == req_id && r.razlog == razlog &&
               r.snaga == snaga && r.odobreno == (razlog == Razlog::OK ? 1 : 0);
    }
};

/// Koren se prihvata i dobija parent_id 0.
TEST(IzvorStanje_RegistracijaKorena)
{
    ProbniIzvor i;
    PROVERI(i.ok);
    PROVERI(i.Registruj(Uloga::AGREGATOR, 1) == IzvorIshod::ODGOVORI);
    PROVERI(i.odgovor.tip == TipPoruke::REGISTER_ACK);
    PROVERI(i.odgovor.telo.ack.status == StatusRegistracije::PRIHVACEN);
    PROVERI_JEDNAKO(0, i.odgovor.telo.ack.parent_id);
    PROVERI(i.s.koren_povezan);
    PROVERI_JEDNAKO(1, i.s.koren_id);
    PROVERI_JEDNAKO(0, i.s.brojaci.gresaka_protokola);
}

/// Uređaj, ID van opsega agregatora i druga poruka pre registracije su greška protokola.
TEST(IzvorStanje_NeispravnaRegistracija)
{
    ProbniIzvor i;
    PROVERI(i.ok);
    PROVERI(i.Registruj(Uloga::UREDJAJ, 1000) == IzvorIshod::PREKINI);
    PROVERI(i.Registruj(Uloga::UREDJAJ, 5) == IzvorIshod::PREKINI);
    PROVERI(i.Registruj(Uloga::AGREGATOR, 0) == IzvorIshod::PREKINI);
    PROVERI(i.Registruj(Uloga::AGREGATOR, 1000) == IzvorIshod::PREKINI);
    Poruka p = Poruka_Napravi(TipPoruke::POWER_REQ);
    p.telo.reg.tip_klijenta = Uloga::AGREGATOR;
    p.telo.reg.id = 5;
    PROVERI(IzvorStanje_Registruj(&i.s, &p, &i.odgovor) == IzvorIshod::PREKINI);
    PROVERI(!i.s.koren_povezan);
    PROVERI_JEDNAKO(5, i.s.brojaci.gresaka_protokola);
    PROVERI(i.Registruj(Uloga::AGREGATOR, 999) == IzvorIshod::ODGOVORI);
}

/// Drugi agregator, i sa istim ID-jem, dobija odbijanje, a koren i njegova dodela ostaju.
TEST(IzvorStanje_DrugiKorenSeOdbija)
{
    ProbniIzvor i;
    PROVERI(i.ok && i.Registruj(Uloga::AGREGATOR, 1) == IzvorIshod::ODGOVORI);
    PROVERI(i.Trazi(1, 60000) == IzvorIshod::ODGOVORI);
    const uint32_t ids[] = {1, 2};
    for (uint32_t id : ids) {
        PROVERI(i.Registruj(Uloga::AGREGATOR, id) == IzvorIshod::ODGOVORI_PREKINI);
        PROVERI(i.odgovor.telo.ack.status == StatusRegistracije::DUPLI_ID);
    }
    PROVERI_JEDNAKO(2, i.s.brojaci.odbijenih_registracija);
    PROVERI_JEDNAKO(1, i.s.koren_id);
    PROVERI_JEDNAKO(60000, i.s.dodeljeno);
    PROVERI(i.Trazi(2, 40000) == IzvorIshod::ODGOVORI && i.Odgovor(2, Razlog::OK, 40000));
}

/// Odobrava se tačno do ukupne snage, a ostalo se odbija bez promene stanja.
TEST(IzvorStanje_OdobravaDoUkupneSnage)
{
    ProbniIzvor i;
    PROVERI(i.ok && i.Registruj(Uloga::AGREGATOR, 1) == IzvorIshod::ODGOVORI);
    PROVERI(i.Trazi(1, 60000) == IzvorIshod::ODGOVORI && i.Odgovor(1, Razlog::OK, 60000));
    PROVERI(i.Trazi(2, 40001) == IzvorIshod::ODGOVORI && i.Odgovor(2, Razlog::BUDZET, 0));
    PROVERI_JEDNAKO(60000, i.s.dodeljeno);
    PROVERI(i.Trazi(3, 40000) == IzvorIshod::ODGOVORI && i.Odgovor(3, Razlog::OK, 40000));
    PROVERI(i.Trazi(4, 1) == IzvorIshod::ODGOVORI && i.Odgovor(4, Razlog::BUDZET, 0));
    PROVERI(i.Trazi(5, 0) == IzvorIshod::ODGOVORI && i.Odgovor(5, Razlog::BUDZET, 0));
    PROVERI_JEDNAKO(UKUPNO, IzvorStanje_Zauzeto(&i.s));
    PROVERI_JEDNAKO(2, i.s.brojaci.odobreno);
    PROVERI_JEDNAKO(3, i.s.brojaci.odbijeno);
    PROVERI_JEDNAKO(0, i.s.brojaci.prekrsaja);
}

/// Najveći iznosi: zbir se računa u 64 bita, pa se ne prelama.
TEST(IzvorStanje_NajvecaSnaga)
{
    ProbniIzvor i(UINT32_MAX);
    PROVERI(i.ok && i.Registruj(Uloga::AGREGATOR, 1) == IzvorIshod::ODGOVORI);
    PROVERI(i.Trazi(1, UINT32_MAX) == IzvorIshod::ODGOVORI);
    PROVERI(i.Odgovor(1, Razlog::OK, UINT32_MAX));
    PROVERI(i.Trazi(2, UINT32_MAX) == IzvorIshod::ODGOVORI);
    PROVERI(i.Odgovor(2, Razlog::BUDZET, 0));
    PROVERI(IzvorStanje_Zauzeto(&i.s) == UINT32_MAX);
}

/// Zahtev kome je rok već prošao se odbija, a na samoj granici se još odobrava.
TEST(IzvorStanje_IstekaoRok)
{
    ProbniIzvor i;
    PROVERI(i.ok && i.Registruj(Uloga::AGREGATOR, 1) == IzvorIshod::ODGOVORI);
    PROVERI(i.Trazi(1, 10, T0 + 101, 100) == IzvorIshod::ODGOVORI && i.Odgovor(1, Razlog::ROK, 0));
    PROVERI(i.Trazi(2, 10, T0 + 100, 100) == IzvorIshod::ODGOVORI && i.Odgovor(2, Razlog::OK, 10));
}

/// req_id mora da raste na istoj vezi; nova veza korena počinje ispočetka.
TEST(IzvorStanje_ReqIdRaste)
{
    ProbniIzvor i;
    PROVERI(i.ok && i.Registruj(Uloga::AGREGATOR, 1) == IzvorIshod::ODGOVORI);
    PROVERI(i.Trazi(0, 10) == IzvorIshod::PREKINI);
    PROVERI(i.Trazi(7, 10) == IzvorIshod::ODGOVORI);
    PROVERI(i.Trazi(7, 10) == IzvorIshod::PREKINI);
    PROVERI(i.Trazi(6, 10) == IzvorIshod::PREKINI);
    PROVERI_JEDNAKO(10, i.s.dodeljeno);

    IzvorStanje_PrekidKorena(&i.s, T0);
    PROVERI(i.Registruj(Uloga::AGREGATOR, 1) == IzvorIshod::ODGOVORI);
    PROVERI(i.Trazi(1, 10) == IzvorIshod::ODGOVORI && i.Odgovor(1, Razlog::OK, 10));
}

/// Vraćen višak može odmah ponovo da se odobri. Neispravan povrat ne menja dodelu.
TEST(IzvorStanje_VracanjeViska)
{
    ProbniIzvor i;
    PROVERI(i.ok && i.Registruj(Uloga::AGREGATOR, 1) == IzvorIshod::ODGOVORI);
    PROVERI(i.Trazi(1, UKUPNO) == IzvorIshod::ODGOVORI);
    PROVERI(i.Vrati(0, 30000) == IzvorIshod::NASTAVI);
    PROVERI_JEDNAKO(70000, i.s.dodeljeno);
    PROVERI(i.Trazi(2, 30001) == IzvorIshod::ODGOVORI && i.Odgovor(2, Razlog::BUDZET, 0));
    PROVERI(i.Trazi(3, 30000) == IzvorIshod::ODGOVORI && i.Odgovor(3, Razlog::OK, 30000));

    PROVERI(i.Vrati(0, UKUPNO + 1) == IzvorIshod::PREKINI);
    PROVERI(i.Vrati(0, 0) == IzvorIshod::PREKINI);
    PROVERI(i.Vrati(3, 10) == IzvorIshod::PREKINI);
    PROVERI_JEDNAKO(UKUPNO, i.s.dodeljeno);
    PROVERI(i.Vrati(0, UKUPNO) == IzvorIshod::NASTAVI);
    PROVERI_JEDNAKO(0, IzvorStanje_Zauzeto(&i.s));
}

/// Posle prekida dodela čeka 2 s u karantinu, i kada se koren odmah vrati.
TEST(IzvorStanje_KarantinPoslePrekida)
{
    ProbniIzvor i;
    PROVERI(i.ok && i.Registruj(Uloga::AGREGATOR, 1) == IzvorIshod::ODGOVORI);
    PROVERI(i.Trazi(1, 70000) == IzvorIshod::ODGOVORI);
    IzvorStanje_PrekidKorena(&i.s, T0);
    IzvorStanje_PrekidKorena(&i.s, T0);  // drugi poziv nema dejstvo
    PROVERI_JEDNAKO(1, i.s.brojaci.prekida);
    PROVERI_JEDNAKO(0, i.s.dodeljeno);
    PROVERI_JEDNAKO(70000, IzvorStanje_Zauzeto(&i.s));

    PROVERI(i.Registruj(Uloga::AGREGATOR, 1) == IzvorIshod::ODGOVORI);
    PROVERI(i.Vrati(0, 1) == IzvorIshod::PREKINI);  // nova veza kreće od dodele 0
    PROVERI(i.Trazi(1, 30001) == IzvorIshod::ODGOVORI && i.Odgovor(1, Razlog::BUDZET, 0));
    PROVERI(i.Trazi(2, 30000) == IzvorIshod::ODGOVORI && i.Odgovor(2, Razlog::OK, 30000));

    IzvorStanje_Tick(&i.s, T0 + Konst::KARANTIN_MS - 1);
    PROVERI_JEDNAKO(UKUPNO, IzvorStanje_Zauzeto(&i.s));
    IzvorStanje_Tick(&i.s, T0 + Konst::KARANTIN_MS);
    PROVERI_JEDNAKO(30000, IzvorStanje_Zauzeto(&i.s));
    IzvorStanje_Tick(&i.s, T0 + 10 * Konst::KARANTIN_MS);
    PROVERI_JEDNAKO(30000, i.s.dodeljeno);
    PROVERI(i.Trazi(3, 70000) == IzvorIshod::ODGOVORI && i.Odgovor(3, Razlog::OK, 70000));
}

/// Zahtev vidi karantin istekao do tog trenutka, i ako od isteka nije bilo poziva IzvorStanje_Tick.
TEST(IzvorStanje_ZahtevNaIstekuKarantina)
{
    ProbniIzvor i;
    PROVERI(i.ok && i.Registruj(Uloga::AGREGATOR, 1) == IzvorIshod::ODGOVORI);
    PROVERI(i.Trazi(1, UKUPNO) == IzvorIshod::ODGOVORI);
    IzvorStanje_PrekidKorena(&i.s, T0);
    PROVERI(i.Registruj(Uloga::AGREGATOR, 1) == IzvorIshod::ODGOVORI);

    const uint64_t istek = T0 + Konst::KARANTIN_MS;
    PROVERI(i.Trazi(1, UKUPNO, istek - 1) == IzvorIshod::ODGOVORI);
    PROVERI(i.Odgovor(1, Razlog::BUDZET, 0));
    PROVERI(i.Trazi(2, UKUPNO, istek) == IzvorIshod::ODGOVORI);
    PROVERI(i.Odgovor(2, Razlog::OK, UKUPNO));
    PROVERI_JEDNAKO(UKUPNO, IzvorStanje_Zauzeto(&i.s));
    PROVERI_JEDNAKO(0, i.s.brojaci.prekrsaja);
}

/// Poruke pogrešnog smera, ponovljen REGISTER i poruka bez korena ne menjaju dodelu.
TEST(IzvorStanje_NedozvoljenePoruke)
{
    ProbniIzvor i;
    PROVERI(i.ok);
    PROVERI(i.Trazi(1, 10) == IzvorIshod::PREKINI);  // koren nije povezan
    PROVERI(i.Registruj(Uloga::AGREGATOR, 1) == IzvorIshod::ODGOVORI);
    PROVERI(i.Trazi(1, 500) == IzvorIshod::ODGOVORI);
    const TipPoruke tipovi[] = {TipPoruke::REGISTER, TipPoruke::REGISTER_ACK,
                                TipPoruke::POWER_RESP, TipPoruke::REVOKE, TipPoruke::TICK};
    for (TipPoruke tip : tipovi) {
        const Poruka p = Poruka_Napravi(tip);
        PROVERI(IzvorStanje_Obradi(&i.s, &p, T0, &i.odgovor) == IzvorIshod::PREKINI);
    }
    PROVERI_JEDNAKO(6, i.s.brojaci.gresaka_protokola);
    PROVERI_JEDNAKO(500, i.s.dodeljeno);
}

/// STATUS puni stablo, a onaj sa neispravnim ID-jem se odbacuje bez prekida veze sa korenom.
TEST(IzvorStanje_StatusPuniStablo)
{
    ProbniIzvor i;
    PROVERI(i.ok && i.Registruj(Uloga::AGREGATOR, 1) == IzvorIshod::ODGOVORI);
    PROVERI(i.Status(4, 3) == IzvorIshod::NASTAVI);  // dete pre roditelja
    PROVERI(i.Status(1, 0) == IzvorIshod::NASTAVI);
    PROVERI(i.Status(3, 1) == IzvorIshod::NASTAVI);
    PROVERI_JEDNAKO(3, Stablo_Broj(&i.s.stablo));
    PROVERI_JEDNAKO(3, Stablo_Nadji(&i.s.stablo, 4)->roditelj->id);

    PROVERI(i.Status(0, 1) == IzvorIshod::NASTAVI);
    PROVERI(i.Status(5, 5) == IzvorIshod::NASTAVI);
    PROVERI(i.Status(1000, 1) == IzvorIshod::NASTAVI);
    PROVERI(i.Status(5, 1000) == IzvorIshod::NASTAVI);
    PROVERI_JEDNAKO(4, i.s.brojaci.gresaka_protokola);
    PROVERI_JEDNAKO(3, Stablo_Broj(&i.s.stablo));
    PROVERI(i.s.koren_povezan);
}

/// Samo koren je direktno ispod Izvora. STATUS koji tvrdi drugačije se odbacuje, a stablo ostaje.
TEST(IzvorStanje_StatusPogresnogPolozajaKorena)
{
    ProbniIzvor i;
    PROVERI(i.ok && i.Registruj(Uloga::AGREGATOR, 1) == IzvorIshod::ODGOVORI);
    PROVERI(i.Status(1, 0) == IzvorIshod::NASTAVI);
    PROVERI(i.Status(2, 1) == IzvorIshod::NASTAVI);
    PROVERI_JEDNAKO(0, i.s.brojaci.gresaka_protokola);

    PROVERI(i.Status(2, 0) == IzvorIshod::NASTAVI);
    PROVERI(i.Status(1, 2) == IzvorIshod::NASTAVI);
    PROVERI_JEDNAKO(2, i.s.brojaci.gresaka_protokola);
    PROVERI_JEDNAKO(1, Stablo_Nadji(&i.s.stablo, 2)->roditelj->id);
    PROVERI_JEDNAKO(0, Stablo_Nadji(&i.s.stablo, 1)->roditelj->id);
    PROVERI(i.s.koren_povezan);

    // Posle prekida koren može da bude drugi čvor, a stari koren njegovo dete.
    IzvorStanje_PrekidKorena(&i.s, T0);
    PROVERI(i.Registruj(Uloga::AGREGATOR, 2) == IzvorIshod::ODGOVORI);
    PROVERI(i.Status(2, 0) == IzvorIshod::NASTAVI);
    PROVERI(i.Status(1, 2) == IzvorIshod::NASTAVI);
    PROVERI_JEDNAKO(2, i.s.brojaci.gresaka_protokola);
    PROVERI_JEDNAKO(2, Stablo_Nadji(&i.s.stablo, 1)->roditelj->id);
}

/// Prikaz: red Izvora u kW, stablo ispod njega i skraćivanje kada ne staje.
TEST(IzvorStanje_PrikazTeksta)
{
    ProbniIzvor i(500000);
    PROVERI(i.ok);
    char tekst[512];
    const char* prazno = "Izvor: ukupno=500.000 dodeljeno=0.000 karantin=0.000 "
                         "slobodno=500.000 kW, koren: nije povezan\n";
    PROVERI_JEDNAKO(strlen(prazno), IzvorStanje_Prikaz(&i.s, T0, tekst, sizeof(tekst)));
    PROVERI(strcmp(prazno, tekst) == 0);

    PROVERI(i.Registruj(Uloga::AGREGATOR, 7) == IzvorIshod::ODGOVORI);
    PROVERI(i.Trazi(1, 100007) == IzvorIshod::ODGOVORI);
    IzvorStanje_PrekidKorena(&i.s, T0);
    PROVERI(i.Registruj(Uloga::AGREGATOR, 7) == IzvorIshod::ODGOVORI);
    PROVERI(i.Trazi(1, 1500) == IzvorIshod::ODGOVORI);
    PROVERI(i.Status(7, 0, 1500) == IzvorIshod::NASTAVI);
    const char* ocekivano =
        "Izvor: ukupno=500.000 dodeljeno=1.500 karantin=100.007 slobodno=398.493 kW, "
        "koren: agregator 7\n"
        "  Agregator 7: B=0.000 H=1.500 U=0.000 R=0.000 W=0.000 kW, uredjaja 0, dece 0\n";
    PROVERI_JEDNAKO(strlen(ocekivano), IzvorStanje_Prikaz(&i.s, T0, tekst, sizeof(tekst)));
    PROVERI(strcmp(ocekivano, tekst) == 0);

    // Skraćeno u prvom redu, tačno na njegovom kraju i bez bafera: dužina je uvek puna.
    const size_t granice[] = {10, 98, 99, 100, 120, 0};
    for (size_t g : granice) {
        memset(tekst, 'x', sizeof(tekst));
        PROVERI_JEDNAKO(strlen(ocekivano),
                        IzvorStanje_Prikaz(&i.s, T0, g > 0 ? tekst : nullptr, g));
        PROVERI(tekst[g] == 'x');
        PROVERI(g == 0 || (strlen(tekst) == g - 1 && strncmp(ocekivano, tekst, g - 1) == 0));
    }
}

/// 100.000 nasumičnih događaja: zauzeto nikad ne prelazi ukupno i slaže se sa nezavisnim računom.
TEST(IzvorStanje_NasumicniDogadjaji)
{
    ProbniIzvor i;
    PROVERI(i.ok);
    uint64_t sada = T0;
    uint32_t req_id = 0;
    uint64_t drzi = 0;                  // šta koren drži po odgovorima koje je dobio
    uint64_t ranije[64] = {};           // dodele prekinutih veza
    uint64_t istice[64] = {};
    uint32_t prekida = 0;
    uint32_t x = 2463534242U;  // xorshift32 sa stalnim početkom: test je ponovljiv
    for (uint32_t korak = 0; korak < 100000; ++korak) {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        sada += x % 20;
        IzvorStanje_Tick(&i.s, sada);
        const uint32_t sta = (x >> 8) % 100;
        if (!i.s.koren_povezan) {
            PROVERI(i.Registruj(Uloga::AGREGATOR, 1) == IzvorIshod::ODGOVORI);
            req_id = 0;
        } else if (sta < 2) {
            ranije[prekida % 64] = drzi;
            istice[prekida % 64] = sada + Konst::KARANTIN_MS;
            ++prekida;
            drzi = 0;
            IzvorStanje_PrekidKorena(&i.s, sada);
        } else if (sta < 60) {
            Poruka p = Poruka_Napravi(TipPoruke::POWER_REQ);
            p.vreme_prijema_ms = sada;
            p.telo.req = {++req_id, 1 + (x >> 12) % 40000, 5000};
            PROVERI(IzvorStanje_Obradi(&i.s, &p, sada, &i.odgovor) == IzvorIshod::ODGOVORI);
            PROVERI_JEDNAKO(req_id, i.odgovor.telo.resp.req_id);
            drzi += i.odgovor.telo.resp.snaga;
        } else if (drzi > 0) {
            const SnagaW iznos = static_cast<SnagaW>(1 + (x >> 12) % drzi);
            PROVERI(i.Vrati(0, iznos) == IzvorIshod::NASTAVI);
            drzi -= iznos;
        }
        uint64_t zauzeto = drzi;
        for (uint32_t k = 0; k < 64; ++k) {
            zauzeto += istice[k] > sada ? ranije[k] : 0;
        }
        PROVERI_JEDNAKO(zauzeto, IzvorStanje_Zauzeto(&i.s));
        PROVERI(zauzeto <= UKUPNO);
    }
    PROVERI(prekida > 1000);
    PROVERI(i.s.brojaci.odobreno > 1000 && i.s.brojaci.odbijeno > 1000);
    PROVERI_JEDNAKO(0, i.s.brojaci.prekrsaja);
    PROVERI_JEDNAKO(0, i.s.brojaci.gresaka_protokola);
}
