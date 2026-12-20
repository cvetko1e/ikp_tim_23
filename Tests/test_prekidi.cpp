#include "platforma.h"

#include "konstante.h"
#include "obrada.h"
#include "obrada_pomoc.h"
#include "test_okvir.h"

#include <process.h>
#include <string.h>

// Rokovi, prekidi i gašenje (A5). Bez mreže i, osim u testu petlje, bez niti.

static const IdVeze BEZ_VEZE = {INVALID_SOCKET, 0};

static void Tick(Ispitni* c, uint64_t sada)
{
    c->sada = sada;
    Dogadjaj(c, TipPoruke::TICK, BEZ_VEZE);
}

/// Sledeća poruka je ZATVORI za datu vezu.
static bool Zatvoreno(Ispitni* c, const IdVeze& veza)
{
    Poruka p;
    return Sledeca(c, TipPoruke::ZATVORI, veza, &p);
}

/// Klijent preko upita roditelju dobija snagu. Posle poziva je izlaz prazan.
static void DajSnagu(Ispitni* c, const IdVeze& veza, uint32_t req_id, SnagaW snaga)
{
    Zatrazi(c, veza, req_id, snaga, 5000);
    Odgovor(c, c->o.poslednji_up_req_id, snaga);
    IsprazniIzlaz(c);
}

// ---------------------------------------------------------------------------------------------
// Rokovi
// ---------------------------------------------------------------------------------------------

/// TICK odbija istekle zahteve i iz sredine liste, a tačno na isteku roka zahtev još čeka.
TEST(Prekidi_RokNaTick)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 100));
    Zatrazi(&c, UREDJAJ_A, 1, 10000, 5000);
    Zatrazi(&c, UREDJAJ_B, 1, 20000, 1000);
    Zatrazi(&c, DETE, 1, 30000, 5000);
    IsprazniIzlaz(&c);

    Tick(&c, T0 + 1000);
    PROVERI(Prazan(&c));
    PROVERI(Stanje(&c, 0, 0, 60000, 60000));
    Tick(&c, T0 + 1001);
    PROVERI(Odgovoreno(&c, UREDJAJ_B, 1, Razlog::ROK, 0));
    PROVERI(Prazan(&c));
    PROVERI(Stanje(&c, 0, 0, 40000, 40000));
    PROVERI_JEDNAKO(1, c.o.brojaci.isteklih_upita);

    Odgovor(&c, 1, 10000);
    Odgovor(&c, 3, 30000);
    PROVERI(Odgovoreno(&c, UREDJAJ_A, 1, Razlog::OK, 10000));
    PROVERI(Odgovoreno(&c, DETE, 1, Razlog::OK, 30000));
    Oslobodi(&c);
}

/// Istekao upit se jednom skida iz R. Zakasnelo odobrenje se vraća tačno jednom i ne menja H.
TEST(Prekidi_ZakasneloOdobrenje)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 100));
    DajSnagu(&c, UREDJAJ_B, 1, 5000);
    Zatrazi(&c, UREDJAJ_A, 1, 10000, 1000);
    PROVERI(Upitano(&c, 2, 10000, 700));
    Tick(&c, T0 + 1001);
    PROVERI(Odgovoreno(&c, UREDJAJ_A, 1, Razlog::ROK, 0));
    PROVERI(Stanje(&c, 5000, 5000, 0, 0));
    Tick(&c, T0 + 1101);
    PROVERI(Stanje(&c, 5000, 5000, 0, 0));
    PROVERI_JEDNAKO(1, c.o.brojaci.isteklih_upita);

    Odgovor(&c, 2, 10000);
    PROVERI(Vraceno(&c, 10000));
    PROVERI(Stanje(&c, 5000, 5000, 0, 0));
    Odgovor(&c, 2, 10000);
    PROVERI(Prazan(&c));
    PROVERI_JEDNAKO(1, c.o.brojaci.gresaka_protokola);
    Oslobodi(&c);
}

/// Kasni odgovor ispod praga mora se vratiti u celosti i pre narednog TICK-a.
TEST(Prekidi_OdgovorIzmedjuTickova)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 30));
    DajSnagu(&c, UREDJAJ_B, 1, 5000);
    Zatrazi(&c, UREDJAJ_A, 1, 10000, 1000);
    PROVERI(Upitano(&c, 2, 10000, 700));
    Tick(&c, T0 + 1000);
    c.sada = T0 + 1001;
    Odgovor(&c, 2, 10000);
    PROVERI(Odgovoreno(&c, UREDJAJ_A, 1, Razlog::ROK, 0));
    PROVERI(Vraceno(&c, 10000));
    PROVERI(Stanje(&c, 5000, 5000, 0, 0));
    Tick(&c, T0 + 1100);
    Odgovor(&c, 2, 10000);
    PROVERI(Prazan(&c));
    PROVERI_JEDNAKO(1, c.o.brojaci.isteklih_upita);
    PROVERI_JEDNAKO(1, c.o.brojaci.gresaka_protokola);
    PROVERI_JEDNAKO(0, HashMap_Broj(&c.o.upiti));
    Oslobodi(&c);
}

/// Ako je A otišao, B ne sme koristiti odgovor na istekli upit za A.
TEST(Prekidi_TudjiUpitIzmedjuTickova)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 30));
    Zatrazi(&c, UREDJAJ_A, 1, 10000, 1000);
    Dogadjaj(&c, TipPoruke::DISCONNECT, UREDJAJ_A);
    IsprazniIzlaz(&c);
    Zatrazi(&c, UREDJAJ_B, 1, 8000, 5000);
    PROVERI(Prazan(&c));
    c.sada = T0 + 1001;
    Odgovor(&c, 1, 10000);
    PROVERI(Odgovoreno(&c, UREDJAJ_B, 1, Razlog::ODOZGO, 0));
    PROVERI(Vraceno(&c, 10000));
    PROVERI(Prazan(&c));
    PROVERI(Stanje(&c, 0, 0, 0, 0));
    Oslobodi(&c);
}

/// Zakasnelo odbijanje samo briše zapis upita.
TEST(Prekidi_ZakasneloOdbijanje)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 100));
    Zatrazi(&c, UREDJAJ_A, 1, 10000, 1000);
    Tick(&c, T0 + 1001);
    IsprazniIzlaz(&c);
    PROVERI_JEDNAKO(1, HashMap_Broj(&c.o.upiti));
    Odgovor(&c, 1, 0);
    PROVERI(Prazan(&c));
    PROVERI_JEDNAKO(0, HashMap_Broj(&c.o.upiti));
    PROVERI(Stanje(&c, 0, 0, 0, 0));
    Oslobodi(&c);
}

/// Zahtev pokriven tuđim upitom odbija se kada taj upit istekne, iako njegov rok još traje.
TEST(Prekidi_IstekaoTudjiUpit)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 100));
    Zatrazi(&c, UREDJAJ_A, 1, 10000, 1000);
    Dogadjaj(&c, TipPoruke::DISCONNECT, UREDJAJ_A);
    IsprazniIzlaz(&c);
    PROVERI(Stanje(&c, 0, 0, 10000, 0));
    Zatrazi(&c, UREDJAJ_B, 1, 8000, 5000);
    PROVERI(Prazan(&c));
    Tick(&c, T0 + 1001);
    PROVERI(Odgovoreno(&c, UREDJAJ_B, 1, Razlog::ODOZGO, 0));
    PROVERI(Stanje(&c, 0, 0, 0, 0));
    Oslobodi(&c);
}

// ---------------------------------------------------------------------------------------------
// Prekid veze sa klijentom
// ---------------------------------------------------------------------------------------------

/// Snaga prekinute veze ostaje u U tačno 2 s i oslobađa se jednom. Nova prijava istog uređaja to
/// ne skraćuje.
TEST(Prekidi_KlijentIKarantin)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 0));
    DajSnagu(&c, UREDJAJ_A, 1, 30000);
    DajSnagu(&c, UREDJAJ_A, 2, 10000);
    Zatrazi(&c, UREDJAJ_A, 3, 5000, 60000);
    IsprazniIzlaz(&c);

    Dogadjaj(&c, TipPoruke::DISCONNECT, UREDJAJ_A);
    PROVERI(Zatvoreno(&c, UREDJAJ_A));
    PROVERI(Prazan(&c));
    PROVERI(Stanje(&c, 40000, 40000, 5000, 0));
    PROVERI_JEDNAKO(0, HashMap_Broj(&c.o.odobrenja));
    PROVERI_JEDNAKO(1, c.o.br_uredjaja);

    const IdVeze nova = {UREDJAJ_A.soket, 50};
    Registruj(&c, nova, Uloga::UREDJAJ, 1001, 0);
    Poruka p;
    PROVERI(Sledeca(&c, TipPoruke::REGISTER_ACK, nova, &p));
    PROVERI(p.telo.ack.status == StatusRegistracije::PRIHVACEN);

    Tick(&c, T0 + 1999);
    PROVERI(Prazan(&c));
    PROVERI(Stanje(&c, 40000, 40000, 5000, 0));
    Tick(&c, T0 + 2000);
    PROVERI(Vraceno(&c, 40000));
    PROVERI(Stanje(&c, 0, 0, 5000, 0));
    Tick(&c, T0 + 2100);
    PROVERI(Prazan(&c));
    PROVERI(Stanje(&c, 0, 0, 5000, 0));
    Oslobodi(&c);
}

/// Prvi zahtev posle isteka vidi slobodnu snagu i ako novi TICK još nije stigao.
TEST(Prekidi_KarantinIzmedjuTickova)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 100));
    DajSnagu(&c, UREDJAJ_A, 1, 100000);
    Dogadjaj(&c, TipPoruke::DISCONNECT, UREDJAJ_A);
    PROVERI(Zatvoreno(&c, UREDJAJ_A));
    Tick(&c, T0 + Konst::KARANTIN_MS - 1);
    Zatrazi(&c, UREDJAJ_B, 1, 100000, 5000);
    PROVERI(Odgovoreno(&c, UREDJAJ_B, 1, Razlog::BUDZET, 0));
    c.sada = T0 + Konst::KARANTIN_MS;
    Zatrazi(&c, UREDJAJ_B, 2, 100000, 5000);
    PROVERI(Odgovoreno(&c, UREDJAJ_B, 2, Razlog::OK, 100000));
    Tick(&c, c.sada + 100);
    PROVERI(Stanje(&c, 100000, 100000, 0, 0));
    PROVERI(Prazan(&c));
    Oslobodi(&c);
}

/// Istekao zahtev se pre TICK-a više ne računa u W, pa nov zahtev ne dobija pogrešno BUDZET.
TEST(Prekidi_IstekaoZahtevIzmedjuTickova)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 30));
    Zatrazi(&c, UREDJAJ_A, 1, 100000, 1000);
    PROVERI(Upitano(&c, 1, 100000, 700));
    c.sada = T0 + 1000;
    Zatrazi(&c, UREDJAJ_B, 1, 50000, 5000);  // tačno na isteku roka A još čeka
    PROVERI(Odgovoreno(&c, UREDJAJ_B, 1, Razlog::BUDZET, 0));

    c.sada = T0 + 1001;
    Zatrazi(&c, UREDJAJ_B, 2, 50000, 5000);
    PROVERI(Odgovoreno(&c, UREDJAJ_A, 1, Razlog::ROK, 0));
    PROVERI(Upitano(&c, 2, 50000, 4700));
    PROVERI(Stanje(&c, 0, 0, 50000, 50000));
    PROVERI_JEDNAKO(1, c.o.brojaci.isteklih_upita);
    Oslobodi(&c);
}

/// Nov zahtev se ne oslanja na upit kome je rok prošao pre TICK-a, već šalje svoj.
TEST(Prekidi_IstekaoUpitNePokrivaNovZahtev)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 30));
    Zatrazi(&c, UREDJAJ_A, 1, 10000, 1000);
    Dogadjaj(&c, TipPoruke::DISCONNECT, UREDJAJ_A);
    IsprazniIzlaz(&c);
    c.sada = T0 + 1001;
    Zatrazi(&c, UREDJAJ_B, 1, 10000, 5000);
    PROVERI(Upitano(&c, 2, 10000, 4700));
    Odgovor(&c, 1, 10000);
    PROVERI(Vraceno(&c, 10000));
    Odgovor(&c, 2, 10000);
    PROVERI(Odgovoreno(&c, UREDJAJ_B, 1, Razlog::OK, 10000));
    PROVERI(Stanje(&c, 10000, 10000, 0, 0));
    Oslobodi(&c);
}

/// Iznos za koji nije bilo memorije u redu karantina oslobađa se jednom, na svom roku, a gubitak
/// roditelja ga briše. Neuspeo upis se ovde simulira premeštanjem iznosa iz reda u rezervu.
TEST(Prekidi_RezervaKarantina)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 100));
    DajSnagu(&c, UREDJAJ_A, 1, 30000);
    DajSnagu(&c, UREDJAJ_B, 1, 20000);
    Dogadjaj(&c, TipPoruke::DISCONNECT, UREDJAJ_A);
    Karantin_Isprazni(&c.o.karantin);
    c.o.rezerva_karantina = 30000;
    c.o.rezerva_do_ms = T0 + Konst::KARANTIN_MS;

    Tick(&c, T0 + Konst::KARANTIN_MS - 1);
    PROVERI(Stanje(&c, 50000, 50000, 0, 0));
    Tick(&c, T0 + Konst::KARANTIN_MS);
    PROVERI(Stanje(&c, 50000, 20000, 0, 0));
    Tick(&c, T0 + Konst::KARANTIN_MS + 100);
    PROVERI(Stanje(&c, 50000, 20000, 0, 0));

    Dogadjaj(&c, TipPoruke::DISCONNECT, UREDJAJ_B);
    Karantin_Isprazni(&c.o.karantin);
    c.o.rezerva_karantina = 20000;
    c.o.rezerva_do_ms = c.sada + Konst::KARANTIN_MS;
    Dogadjaj(&c, TipPoruke::PARENT_DOWN, RODITELJ);
    PROVERI_JEDNAKO(0, c.o.rezerva_karantina);
    PROVERI(Stanje(&c, 0, 0, 0, 0));
    Tick(&c, c.sada + Konst::KARANTIN_MS);
    PROVERI(Stanje(&c, 0, 0, 0, 0));
    Oslobodi(&c);
}

/// Prekid briše samo zahteve i odobrenja te veze. Kada ode prvi iz liste, sledeći može na red.
TEST(Prekidi_KlijentIzListeCekanja)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 100));
    DajSnagu(&c, UREDJAJ_B, 1, 20000);
    Vrati(&c, UREDJAJ_B, 1, 0);
    DajSnagu(&c, UREDJAJ_B, 2, 4000);  // iz H = 20 kW, bez novog upita
    Zatrazi(&c, DETE, 1, 50000, 5000);
    Zatrazi(&c, UREDJAJ_B, 3, 10000, 5000);
    Zatrazi(&c, DETE, 2, 1000, 5000);
    IsprazniIzlaz(&c);

    Dogadjaj(&c, TipPoruke::DISCONNECT, DETE);
    PROVERI(Zatvoreno(&c, DETE));
    PROVERI(Odgovoreno(&c, UREDJAJ_B, 3, Razlog::OK, 10000));
    PROVERI(Prazan(&c));
    PROVERI_JEDNAKO(14000, c.o.U);
    PROVERI_JEDNAKO(0, c.o.W);
    PROVERI_JEDNAKO(0, c.o.br_dece);
    PROVERI_JEDNAKO(0, Karantin_Broj(&c.o.karantin));
    PROVERI_JEDNAKO(2, HashMap_Broj(&c.o.odobrenja));
    PROVERI_JEDNAKO(0, c.o.brojaci.prekrsaja);
    Oslobodi(&c);
}

/// Snaga iz karantina odobrava zahtev koji čeka.
TEST(Prekidi_KarantinOdobravaCekanje)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 0));
    DajSnagu(&c, UREDJAJ_A, 1, 60000);
    Dogadjaj(&c, TipPoruke::DISCONNECT, UREDJAJ_A);
    IsprazniIzlaz(&c);
    Zatrazi(&c, UREDJAJ_B, 1, 60000, 5000);  // 60 u karantinu + 60 > B
    PROVERI(Odgovoreno(&c, UREDJAJ_B, 1, Razlog::BUDZET, 0));
    Zatrazi(&c, UREDJAJ_B, 2, 40000, 5000);
    PROVERI(Upitano(&c, 2, 40000, 4700));
    Tick(&c, T0 + 2000);
    PROVERI(Odgovoreno(&c, UREDJAJ_B, 2, Razlog::OK, 40000));
    PROVERI(Vraceno(&c, 20000));
    PROVERI(Stanje(&c, 40000, 40000, 40000, 0));
    Oslobodi(&c);
}

/// Svaki DISCONNECT dobija tačno jedan ZATVORI. Neregistrovana i stara veza ne menjaju stanje.
TEST(Prekidi_NepoznataVeza)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 100));
    DajSnagu(&c, UREDJAJ_A, 1, 10000);
    const IdVeze stara = {UREDJAJ_A.soket, 1};
    const IdVeze nepoznata = {70, 70};
    Dogadjaj(&c, TipPoruke::DISCONNECT, stara);
    PROVERI(Zatvoreno(&c, stara));
    Dogadjaj(&c, TipPoruke::DISCONNECT, nepoznata);
    PROVERI(Zatvoreno(&c, nepoznata));
    PROVERI(Prazan(&c));
    PROVERI(Stanje(&c, 10000, 10000, 0, 0));
    PROVERI_JEDNAKO(2, c.o.br_uredjaja);
    PROVERI_JEDNAKO(0, Karantin_Broj(&c.o.karantin));
    Oslobodi(&c);
}

// ---------------------------------------------------------------------------------------------
// Gubitak roditelja
// ---------------------------------------------------------------------------------------------

/// Šta je čvor poslao jednom klijentu ili roditelju.
struct Poslato {
    uint32_t odbijenih;
    uint32_t opoziva;
    uint32_t prekida;
    uint32_t zatvaranja;
    uint32_t ostalih;
    bool     redosled;  ///< PREKINI je došao posle REVOKE
    Razlog   razlog;
};

/// Prazni izlaz i razvrstava poruke za A, B, dete i roditelja, tim redom.
static void Razvrstaj(Ispitni* c, Poslato* s)
{
    memset(s, 0, 4 * sizeof(Poslato));
    const IdVeze veze[] = {UREDJAJ_A, UREDJAJ_B, DETE, RODITELJ};
    Poruka p;
    while (Red_Uzmi(&c->izlaz, &p, 0) == IshodReda::Preuzeto) {
        for (int i = 0; i < 4; ++i) {
            if (veze[i].broj != p.veza.broj) {
                continue;
            }
            if (p.tip == TipPoruke::POWER_RESP && p.telo.resp.odobreno == 0) {
                ++s[i].odbijenih;
                s[i].razlog = p.telo.resp.razlog;
            } else if (p.tip == TipPoruke::REVOKE) {
                ++s[i].opoziva;
                s[i].razlog = p.telo.revoke.razlog;
            } else if (p.tip == TipPoruke::PREKINI) {
                ++s[i].prekida;
                s[i].redosled = s[i].opoziva == 1;
            } else if (p.tip == TipPoruke::ZATVORI) {
                ++s[i].zatvaranja;
            } else {
                ++s[i].ostalih;
            }
        }
    }
}

/// Čvor u kome A i dete imaju snagu, B čeka, jedan upit je na putu, a nešto je i u karantinu.
static bool PripremiPunCvor(Ispitni* c)
{
    if (!PripremiPovezan(c, 100000, 100)) {
        return false;
    }
    const IdVeze otisao = {60, 6};
    Registruj(c, otisao, Uloga::UREDJAJ, 1003, 0);
    DajSnagu(c, otisao, 1, 5000);
    Dogadjaj(c, TipPoruke::DISCONNECT, otisao);
    DajSnagu(c, UREDJAJ_A, 1, 10000);
    DajSnagu(c, DETE, 1, 20000);
    Zatrazi(c, UREDJAJ_B, 1, 7000, 5000);
    IsprazniIzlaz(c);
    return Stanje(c, 35000, 35000, 7000, 7000) && Karantin_Ukupno(&c->o.karantin) == 5000;
}

/// PARENT_DOWN: odbijanje, REVOKE svima, PREKINI samo podređenom agregatoru, stanje na 0.
TEST(Prekidi_GubitakRoditelja)
{
    Ispitni c;
    PROVERI(PripremiPunCvor(&c));
    Dogadjaj(&c, TipPoruke::PARENT_DOWN, RODITELJ);
    Poslato s[4];
    Razvrstaj(&c, s);
    PROVERI(s[0].opoziva == 1 && s[0].prekida == 0 && s[0].odbijenih == 0);
    PROVERI(s[1].opoziva == 1 && s[1].prekida == 0 && s[1].odbijenih == 1);
    PROVERI(s[2].opoziva == 1 && s[2].prekida == 1 && s[2].redosled);
    PROVERI(s[3].zatvaranja == 1 && s[3].ostalih == 0);
    PROVERI(s[0].razlog == Razlog::BEZ_RODITELJA && s[1].razlog == Razlog::BEZ_RODITELJA);
    PROVERI(Stanje(&c, 0, 0, 0, 0));
    PROVERI_JEDNAKO(0, Karantin_Broj(&c.o.karantin));
    PROVERI_JEDNAKO(0, HashMap_Broj(&c.o.upiti));
    PROVERI_JEDNAKO(2, c.o.br_uredjaja);

    // Uređaj je ostao povezan: stari RELEASE nema dejstvo, a nov zahtev se odbija.
    Vrati(&c, UREDJAJ_A, 1, 0);
    PROVERI(Prazan(&c));
    Zatrazi(&c, UREDJAJ_A, 2, 1000, 5000);
    PROVERI(Odgovoreno(&c, UREDJAJ_A, 2, Razlog::BEZ_RODITELJA, 0));
    Tick(&c, T0 + 2000);
    PROVERI(Stanje(&c, 0, 0, 0, 0));
    Oslobodi(&c);
}

/// Signal za novu vezu stiže tek na prvi TICK posle 2 s, i to jednom, sa identitetom stare veze.
TEST(Prekidi_PovezivanjePosleDveSekunde)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 100));
    IdVeze stara = BEZ_VEZE;
    Dogadjaj(&c, TipPoruke::PARENT_DOWN, RODITELJ);
    PROVERI(!Obrada_PreuzmiPovezivanje(&c.o, &stara));
    Tick(&c, T0 + 1999);
    PROVERI(!Obrada_PreuzmiPovezivanje(&c.o, &stara));
    Tick(&c, T0 + 2000);
    PROVERI(Obrada_PreuzmiPovezivanje(&c.o, &stara));
    PROVERI(stara.soket == RODITELJ.soket && stara.broj == RODITELJ.broj);
    Tick(&c, T0 + 2100);
    PROVERI(!Obrada_PreuzmiPovezivanje(&c.o, &stara));
    Oslobodi(&c);
}

/// Posle ponovnog povezivanja kreće se od H = 0, a poruke stare veze nemaju dejstvo.
TEST(Prekidi_PonovnoPovezivanje)
{
    Ispitni c;
    PROVERI(PripremiPunCvor(&c));
    const uint32_t stari_upit = c.o.poslednji_up_req_id;
    Dogadjaj(&c, TipPoruke::PARENT_DOWN, RODITELJ);
    Tick(&c, T0 + 2000);
    IdVeze stara;
    PROVERI(Obrada_PreuzmiPovezivanje(&c.o, &stara));
    const IdVeze nova = {RODITELJ.soket, 90};
    Dogadjaj(&c, TipPoruke::PARENT_UP, nova);
    IsprazniIzlaz(&c);
    Ack(&c, RODITELJ, StatusRegistracije::PRIHVACEN, 3);
    PROVERI(c.o.stanje_roditelja == StanjeRegistracije::CEKA_ACK);
    Ack(&c, nova, StatusRegistracije::PRIHVACEN, 5);
    PROVERI(c.o.stanje_roditelja == StanjeRegistracije::AKTIVNA);
    PROVERI_JEDNAKO(5, c.o.parent_id);

    Odgovor(&c, stari_upit, 7000);  // stigao sa stare veze
    Dogadjaj(&c, TipPoruke::REVOKE, RODITELJ);
    PROVERI(Prazan(&c));
    Zatrazi(&c, UREDJAJ_A, 2, 1000, 5000);
    Poruka p;
    PROVERI(Sledeca(&c, TipPoruke::POWER_REQ, nova, &p));
    PROVERI_JEDNAKO(stari_upit + 1, p.telo.req.req_id);
    PROVERI(Stanje(&c, 0, 0, 1000, 1000));

    // Zakasneli PARENT_DOWN stare veze: samo ZATVORI.
    Dogadjaj(&c, TipPoruke::PARENT_DOWN, RODITELJ);
    PROVERI(Zatvoreno(&c, RODITELJ));
    PROVERI(Prazan(&c));
    PROVERI(c.o.stanje_roditelja == StanjeRegistracije::AKTIVNA);
    PROVERI(!c.o.ceka_povezivanje);
    Oslobodi(&c);
}

/// REVOKE od roditelja poništava sve, a PARENT_DOWN posle njega samo zatvara i zakazuje vezu.
TEST(Prekidi_PrimljenRevoke)
{
    Ispitni c;
    PROVERI(PripremiPunCvor(&c));
    Dogadjaj(&c, TipPoruke::REVOKE, UREDJAJ_A);  // samo roditelj sme da opozove
    PROVERI(Stanje(&c, 35000, 35000, 7000, 7000));

    Dogadjaj(&c, TipPoruke::REVOKE, RODITELJ);
    Poslato s[4];
    Razvrstaj(&c, s);
    PROVERI(s[0].opoziva == 1 && s[1].opoziva == 1 && s[1].odbijenih == 1);
    PROVERI(s[2].opoziva == 1 && s[2].prekida == 1);
    PROVERI(s[3].zatvaranja == 0 && s[3].ostalih == 0);
    PROVERI(Stanje(&c, 0, 0, 0, 0));
    Zatrazi(&c, UREDJAJ_A, 2, 1000, 5000);
    PROVERI(Odgovoreno(&c, UREDJAJ_A, 2, Razlog::BEZ_RODITELJA, 0));

    c.sada = T0 + 500;
    Dogadjaj(&c, TipPoruke::PARENT_DOWN, RODITELJ);
    PROVERI(Zatvoreno(&c, RODITELJ));
    PROVERI(Prazan(&c));
    IdVeze stara;
    Tick(&c, T0 + 2499);
    PROVERI(!Obrada_PreuzmiPovezivanje(&c.o, &stara));
    Tick(&c, T0 + 2500);
    PROVERI(Obrada_PreuzmiPovezivanje(&c.o, &stara));
    Oslobodi(&c);
}

/// Poruke koje je dete poslalo pre nego što je primilo REVOKE odbacuju se, a isto dete sme da se
/// prijavi i pre DISCONNECT-a stare veze.
TEST(Prekidi_OpozvanoDete)
{
    Ispitni c;
    PROVERI(PripremiPunCvor(&c));
    Dogadjaj(&c, TipPoruke::PARENT_DOWN, RODITELJ);
    const IdVeze roditelj2 = {11, 80};
    Dogadjaj(&c, TipPoruke::PARENT_UP, roditelj2);
    Ack(&c, roditelj2, StatusRegistracije::PRIHVACEN, 3);
    IsprazniIzlaz(&c);

    Zatrazi(&c, DETE, 2, 1000, 5000);
    Vrati(&c, DETE, 0, 20000);
    PROVERI(Prazan(&c));
    PROVERI(Stanje(&c, 0, 0, 0, 0));
    PROVERI_JEDNAKO(0, c.o.brojaci.gresaka_protokola);

    const IdVeze nova = {41, 81};
    Registruj(&c, nova, Uloga::AGREGATOR, 9, 50000);
    Poruka p;
    PROVERI(Sledeca(&c, TipPoruke::REGISTER_ACK, nova, &p));
    PROVERI(p.telo.ack.status == StatusRegistracije::PRIHVACEN);
    PROVERI_JEDNAKO(1, c.o.br_dece);

    Dogadjaj(&c, TipPoruke::DISCONNECT, DETE);
    PROVERI(Zatvoreno(&c, DETE));
    PROVERI(Prazan(&c));
    PROVERI_JEDNAKO(1, c.o.br_dece);
    PROVERI_JEDNAKO(0, Karantin_Broj(&c.o.karantin));
    Zatrazi(&c, nova, 1, 1000, 5000);
    PROVERI(Sledeca(&c, TipPoruke::POWER_REQ, roditelj2, &p));
    Oslobodi(&c);
}

/// Odbijena registracija: roditelj prekida vezu, a čvor čeka 2 s i ne dira svoju decu.
TEST(Prekidi_OdbijenaRegistracija)
{
    Ispitni c;
    PROVERI(Pripremi(&c, 100000, 100));
    Registruj(&c, DETE, Uloga::AGREGATOR, 9, 50000);
    Dogadjaj(&c, TipPoruke::PARENT_UP, RODITELJ);
    Ack(&c, RODITELJ, StatusRegistracije::DUPLI_ID, 3);
    IsprazniIzlaz(&c);
    Dogadjaj(&c, TipPoruke::PARENT_DOWN, RODITELJ);
    PROVERI(Zatvoreno(&c, RODITELJ));
    PROVERI(Prazan(&c));
    IdVeze stara;
    Tick(&c, T0 + 1999);
    PROVERI(!Obrada_PreuzmiPovezivanje(&c.o, &stara));
    Tick(&c, T0 + 2000);
    PROVERI(Obrada_PreuzmiPovezivanje(&c.o, &stara));
    Oslobodi(&c);
}

/// I odgovor na istekao upit mora da bude usklađen: neispravan iznos se ne vraća, već se veza
/// prekida.
TEST(Prekidi_NeskladanOdgovorPosleRoka)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 100));
    Zatrazi(&c, UREDJAJ_A, 1, 10000, 1000);
    Tick(&c, T0 + 1001);
    IsprazniIzlaz(&c);
    Poruka p = Poruka_Napravi(TipPoruke::POWER_RESP);
    p.telo.resp = {1, 1, Razlog::BUDZET, 10000};
    Obradi(&c, &p, RODITELJ);
    PROVERI(Sledeca(&c, TipPoruke::PREKINI, RODITELJ, &p));
    while (Red_Uzmi(&c.izlaz, &p, 0) == IshodReda::Preuzeto) {
        PROVERI(p.tip != TipPoruke::RELEASE);
    }
    PROVERI_JEDNAKO(1, c.o.brojaci.gresaka_protokola);
    PROVERI(Stanje(&c, 0, 0, 0, 0));
    Oslobodi(&c);
}

/// Odgovor veći od traženog radi isto što i REVOKE, a PARENT_DOWN zatim samo zakazuje vezu.
TEST(Prekidi_PrevelikOdgovor)
{
    Ispitni c;
    PROVERI(PripremiPunCvor(&c));
    Odgovor(&c, c.o.poslednji_up_req_id, 7001);
    Poslato s[4];
    Razvrstaj(&c, s);
    PROVERI(s[0].opoziva == 1 && s[1].opoziva == 1 && s[1].odbijenih == 1);
    PROVERI(s[2].opoziva == 1 && s[2].prekida == 1);
    PROVERI(s[3].prekida == 1 && s[3].ostalih == 0);
    PROVERI(Stanje(&c, 0, 0, 0, 0));

    Dogadjaj(&c, TipPoruke::PARENT_DOWN, RODITELJ);
    PROVERI(Zatvoreno(&c, RODITELJ));
    PROVERI(Prazan(&c));
    IdVeze stara;
    Tick(&c, T0 + 2000);
    PROVERI(Obrada_PreuzmiPovezivanje(&c.o, &stara));
    Oslobodi(&c);
}

/// Isključen klijent se vratio pre DISCONNECT-a: stara snaga ide u karantin, a nova veza radi.
TEST(Prekidi_VracanjeIskljucenog)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 0));
    DajSnagu(&c, DETE, 1, 30000);
    Vrati(&c, DETE, 0, 30001);  // više nego što ima
    const IdVeze nova = {41, 81};
    Registruj(&c, nova, Uloga::AGREGATOR, 9, 50000);
    DajSnagu(&c, nova, 1, 20000);
    PROVERI(Stanje(&c, 50000, 50000, 0, 0));

    Dogadjaj(&c, TipPoruke::DISCONNECT, DETE);
    PROVERI(Zatvoreno(&c, DETE));
    PROVERI_JEDNAKO(1, c.o.br_dece);
    PROVERI(Stanje(&c, 50000, 50000, 0, 0));
    Tick(&c, T0 + 2000);
    PROVERI(Vraceno(&c, 30000));
    PROVERI(Stanje(&c, 20000, 20000, 0, 0));
    Oslobodi(&c);
}

/// Klijent kome se veza već prekida zbog greške ne dobija REVOKE, ali gubi dodelu.
TEST(Prekidi_RevokeIskljucenogKlijenta)
{
    Ispitni c;
    PROVERI(PripremiPunCvor(&c));
    Vrati(&c, DETE, 0, 0);  // greška protokola
    IsprazniIzlaz(&c);
    Dogadjaj(&c, TipPoruke::PARENT_DOWN, RODITELJ);
    Poslato s[4];
    Razvrstaj(&c, s);
    PROVERI(s[2].opoziva == 0 && s[2].prekida == 0);
    PROVERI(Stanje(&c, 0, 0, 0, 0));
    Dogadjaj(&c, TipPoruke::DISCONNECT, DETE);
    PROVERI(Zatvoreno(&c, DETE));
    PROVERI_JEDNAKO(0, c.o.br_dece);
    PROVERI(Stanje(&c, 0, 0, 0, 0));
    Oslobodi(&c);
}

// ---------------------------------------------------------------------------------------------
// Gašenje i petlja niti
// ---------------------------------------------------------------------------------------------

/// SHUTDOWN: zahtevi se odbijaju sa GASENJE, svi dobijaju REVOKE, a H se ne vraća porukom.
TEST(Prekidi_Gasenje)
{
    Ispitni c;
    PROVERI(PripremiPunCvor(&c));
    Dogadjaj(&c, TipPoruke::SHUTDOWN, BEZ_VEZE);
    Poslato s[4];
    Razvrstaj(&c, s);
    PROVERI(s[0].opoziva == 1 && s[1].opoziva == 1 && s[1].odbijenih == 1);
    PROVERI(s[2].opoziva == 1 && s[2].prekida == 1);
    PROVERI(s[0].razlog == Razlog::GASENJE && s[1].razlog == Razlog::GASENJE);
    PROVERI(s[3].zatvaranja == 0 && s[3].ostalih == 0);
    PROVERI(Stanje(&c, 0, 0, 0, 0));
    Oslobodi(&c);
}

/// Argumenti niti T_obrada u testu.
struct ArgumentiPetlje {
    Obrada* o;
    Red*    ulaz;
    Red*    izlaz;
    IdVeze  stara;
    int     signala;
};

static void ZapamtiSignal(void* kontekst, const IdVeze* stara)
{
    ArgumentiPetlje* a = static_cast<ArgumentiPetlje*>(kontekst);
    a->stara = *stara;
    ++a->signala;
}

static unsigned __stdcall NitPetlje(void* kontekst)
{
    ArgumentiPetlje* a = static_cast<ArgumentiPetlje*>(kontekst);
    Obrada_Petlja(a->o, a->ulaz, a->izlaz, ZapamtiSignal, a);
    return 0;
}

/// Petlja u posebnoj niti: obrađuje sve do SHUTDOWN-a, šalje signal i zatvara izlazni red.
TEST(Prekidi_PetljaUNiti)
{
    Ispitni c;
    PROVERI(Pripremi(&c, 100000, 100));
    Red ulaz;
    PROVERI(Red_Inicijalizuj(&ulaz, 4, 4));
    c.o.ceka_povezivanje = true;  // kao da je 2 s posle prekida upravo prošlo
    c.o.povezi_od_ms = 0;
    c.o.stara_veza = RODITELJ;

    ArgumentiPetlje a = {&c.o, &ulaz, &c.izlaz, BEZ_VEZE, 0};
    const HANDLE nit =
        reinterpret_cast<HANDLE>(_beginthreadex(nullptr, 0, NitPetlje, &a, 0, nullptr));
    PROVERI(nit != nullptr);
    for (uint32_t i = 0; i < 100; ++i) {
        Poruka p = Poruka_Napravi(TipPoruke::REGISTER);
        p.veza = {100 + i, 100 + i};
        p.telo.reg.tip_klijenta = Uloga::UREDJAJ;
        p.telo.reg.id = 1000 + i;
        PROVERI(Red_Stavi(&ulaz, &p));
    }
    Poruka tick = Poruka_Napravi(TipPoruke::TICK);
    PROVERI(Red_Stavi(&ulaz, &tick));
    PROVERI(Red_Stavi(&ulaz, &tick));
    PROVERI(Red_ZavrsiUlaz(&ulaz));
    PROVERI(WaitForSingleObject(nit, 5000) == WAIT_OBJECT_0);
    CloseHandle(nit);

    PROVERI_JEDNAKO(1, a.signala);
    PROVERI_JEDNAKO(RODITELJ.broj, a.stara.broj);
    PROVERI(Red_JeZatvoren(&c.izlaz));
    uint32_t potvrda = 0;
    uint32_t opoziva = 0;
    Poruka p;
    while (Red_Uzmi(&c.izlaz, &p, 0) == IshodReda::Preuzeto) {
        potvrda += p.tip == TipPoruke::REGISTER_ACK ? 1 : 0;
        opoziva += p.tip == TipPoruke::REVOKE ? 1 : 0;
    }
    PROVERI_JEDNAKO(100, potvrda);
    PROVERI_JEDNAKO(100, opoziva);
    Red_Oslobodi(&ulaz);
    Oslobodi(&c);
}

// ---------------------------------------------------------------------------------------------
// Simulacija stabla sa prekidima veza
// ---------------------------------------------------------------------------------------------

// Vreme je simulirano u koracima od 10 ms. Poruke putuju do 30 ms po vezi i čuvaju redosled, a
// prekid se na svakom kraju vidi posle najviše 200 ms. Pošto čvor posle prekida svoje U vraća na
// 0, budžet se proverava iz evidencije uređaja: zbir snage koju stvarno drže.

static const uint32_t SIM_CVOROVA = 4;
static const uint32_t SIM_UREDJAJA = 40;
static const uint32_t SIM_KANALA = SIM_CVOROVA + SIM_UREDJAJA;

/// Poruka na putu, sa vremenom isporuke. Za najave `cvor` kaže kome se isporučuje.
struct SimPaket {
    uint64_t kada;
    uint32_t cvor;
    Poruka   p;
};

/// Veza jednog deteta (čvora ili uređaja) sa roditeljem.
struct SimKanal {
    uint32_t id;        ///< ID deteta
    uint32_t roditelj;  ///< 0 = Izvor
    bool     ziv;
    bool     prekid_deteta;     ///< dete je poslalo PREKINI: prekid kada se `gore` isprazni
    bool     prekid_roditelja;  ///< roditelj je poslao PREKINI: prekid kada se `dole` isprazni
    IdVeze   kod_deteta;
    IdVeze   kod_roditelja;
    uint64_t povezi_u;  ///< kada dete pokušava novu vezu; 0 = ne pokušava
    Lista    gore;      ///< SimPaket ka roditelju
    Lista    dole;      ///< SimPaket ka detetu
    // Samo za uređaj:
    bool     spreman;
    bool     ceka;
    uint32_t req_id;
    uint64_t poslat_u;
    SnagaW   drzi;
};

struct SimStablo {
    Obrada   cvor[SIM_CVOROVA + 1];
    Red      izlaz;
    SimKanal kanal[SIM_KANALA];  ///< prvo čvorovi 1..4, zatim uređaji
    Lista    najave;             ///< DISCONNECT, PARENT_DOWN i odloženi odgovori Izvora
    SnagaW   budzet[SIM_CVOROVA + 1];
    uint32_t roditelj[SIM_CVOROVA + 1];
    uint32_t uredjaja;
    uint64_t sada;
    uint32_t slucajan;
    uint32_t poslednji_broj;
    uint32_t kasni_procenat;  ///< koliko odgovora Izvora kasni
    uint32_t kasni_ms;        ///< najveće kašnjenje
    uint64_t ukupno;
    uint64_t izdato;
    Karantin karantin_izvora;
    // Za proveru na kraju:
    uint64_t najduze_cekanje;
    Razlog   poslednji_razlog;
    uint32_t odobreno, odbijeno, opozvano, prekida, prijavljeno, zatvoreno, duplih, vraceno_izvoru;
    const char* greska;
};

static uint32_t SimSlucajan(SimStablo* s, uint32_t granica)
{
    s->slucajan ^= s->slucajan << 13;
    s->slucajan ^= s->slucajan >> 17;
    s->slucajan ^= s->slucajan << 5;
    return s->slucajan % granica;
}

static void SimNajavi(SimStablo* s, uint32_t cvor, TipPoruke tip, const IdVeze& veza, uint32_t za_ms)
{
    SimPaket paket = {s->sada + za_ms, cvor, Poruka_Napravi(tip)};
    paket.p.veza = veza;
    Lista_DodajNaKraj(&s->najave, &paket);
}

/// Stavlja poruku na vezu. Redosled je očuvan, jer se vreme isporuke nikad ne smanjuje.
static void SimNaVezu(SimStablo* s, Lista* smer, const Poruka& p)
{
    SimPaket paket = {s->sada + SimSlucajan(s, 4) * 10, 0, p};
    ListaCvor* poslednji = Lista_Poslednji(smer);
    if (poslednji != nullptr) {
        const uint64_t pre = static_cast<const SimPaket*>(Lista_Vrednost(poslednji))->kada;
        paket.kada = paket.kada > pre ? paket.kada : pre;
    }
    Lista_DodajNaKraj(smer, &paket);
}

/// Prekida vezu: poruke na putu su izgubljene, a svaki kraj prekid vidi u svoje vreme.
static void SimPrekini(SimStablo* s, SimKanal* k)
{
    k->ziv = false;
    Lista_Isprazni(&k->gore);
    Lista_Isprazni(&k->dole);
    ++s->prekida;
    SimNajavi(s, k->roditelj, TipPoruke::DISCONNECT, k->kod_roditelja, SimSlucajan(s, 21) * 10);
    if (k->id <= SIM_CVOROVA) {
        SimNajavi(s, k->id, TipPoruke::PARENT_DOWN, k->kod_deteta, SimSlucajan(s, 21) * 10);
    } else {
        k->drzi = 0;  // uređaj bez veze nema ni snagu
        k->spreman = false;
        k->ceka = false;
        k->povezi_u = s->sada + 50 + SimSlucajan(s, 100) * 10;
    }
}

/// Prenosi sve što je čvor stavio u izlazni red.
static void SimPrenesi(SimStablo* s)
{
    Poruka p;
    while (Red_Uzmi(&s->izlaz, &p, 0) == IshodReda::Preuzeto) {
        if (p.tip == TipPoruke::ZATVORI) {
            ++s->zatvoreno;
            continue;
        }
        for (uint32_t i = 0; i < SIM_KANALA; ++i) {
            SimKanal* k = &s->kanal[i];
            const bool dete = k->ziv && k->kod_deteta.broj == p.veza.broj;
            const bool roditelj = k->ziv && k->kod_roditelja.broj == p.veza.broj;
            if (p.tip == TipPoruke::PREKINI) {
                k->prekid_deteta = k->prekid_deteta || dete;
                k->prekid_roditelja = k->prekid_roditelja || roditelj;
            } else if (dete) {
                SimNaVezu(s, &k->gore, p);
            } else if (roditelj) {
                SimNaVezu(s, &k->dole, p);
            }
        }
    }
}

static void SimObradi(SimStablo* s, uint32_t cvor, Poruka p)
{
    p.vreme_prijema_ms = s->sada;
    Obrada_Obradi(&s->cvor[cvor], &p, s->sada, &s->izlaz);
    if (!Obrada_ProveriInvarijante(&s->cvor[cvor])) {
        s->greska = "invarijanta ne vazi";
    }
    SimPrenesi(s);
    IdVeze stara;
    if (Obrada_PreuzmiPovezivanje(&s->cvor[cvor], &stara)) {
        SimKanal* k = &s->kanal[cvor - 1];
        if (k->ziv || stara.broj != k->kod_deteta.broj) {
            s->greska = "signal za pogresnu vezu";
        }
        k->povezi_u = s->sada + 10 + SimSlucajan(s, 10) * 10;
    }
}

static void SimPovezi(SimStablo* s, SimKanal* k)
{
    k->povezi_u = 0;
    k->ziv = true;
    k->prekid_deteta = false;
    k->prekid_roditelja = false;
    const uint32_t a = ++s->poslednji_broj;
    const uint32_t b = ++s->poslednji_broj;
    k->kod_deteta = {a, a};
    k->kod_roditelja = {b, b};
    Poruka reg = Poruka_Napravi(TipPoruke::REGISTER);
    reg.telo.reg.id = k->id;
    reg.telo.reg.tip_klijenta = k->id <= SIM_CVOROVA ? Uloga::AGREGATOR : Uloga::UREDJAJ;
    reg.telo.reg.budzet = k->id <= SIM_CVOROVA ? s->budzet[k->id] : 0;
    SimNaVezu(s, &k->gore, reg);
    if (k->id <= SIM_CVOROVA) {
        Poruka up = Poruka_Napravi(TipPoruke::PARENT_UP);
        up.veza = k->kod_deteta;
        SimObradi(s, k->id, up);
    }
}

/// Izvor: registruje koren, odobrava iz ukupne snage i vodi svoj karantin.
static void SimIzvor(SimStablo* s, const Poruka& p)
{
    SimKanal* k = &s->kanal[0];
    if (p.tip == TipPoruke::REGISTER) {
        SimNaVezu(s, &k->dole, Poruka_Napravi(TipPoruke::REGISTER_ACK));
    } else if (p.tip == TipPoruke::RELEASE) {
        if (p.telo.rel.snaga == 0 || p.telo.rel.snaga > s->izdato) {
            s->greska = "koren je vratio vise nego sto ima";
        }
        s->izdato -= p.telo.rel.snaga;
        ++s->vraceno_izvoru;
    } else if (p.tip == TipPoruke::DISCONNECT) {
        Karantin_Dodaj(&s->karantin_izvora, static_cast<SnagaW>(s->izdato), s->sada);
        s->izdato = 0;
        ++s->prijavljeno;
        ++s->zatvoreno;
    } else if (p.tip == TipPoruke::POWER_REQ) {
        const uint64_t zauzeto = s->izdato + Karantin_Ukupno(&s->karantin_izvora);
        const bool ima = zauzeto + p.telo.req.snaga <= s->ukupno;
        SimPaket r = {s->sada, 1, Poruka_Napravi(TipPoruke::POWER_RESP)};
        r.p.veza = k->kod_deteta;
        r.p.telo.resp.req_id = p.telo.req.req_id;
        r.p.telo.resp.odobreno = ima ? 1 : 0;
        r.p.telo.resp.razlog = ima ? Razlog::OK : Razlog::BUDZET;
        r.p.telo.resp.snaga = ima ? p.telo.req.snaga : 0;
        s->izdato += r.p.telo.resp.snaga;
        if (SimSlucajan(s, 100) < s->kasni_procenat) {
            r.kada += s->kasni_ms;
            Lista_DodajNaKraj(&s->najave, &r);
        } else {
            SimNaVezu(s, &k->dole, r.p);
        }
    }
}

/// Poruka stigla uređaju.
static void SimUredjaj(SimStablo* s, SimKanal* k, const Poruka& p)
{
    if (p.tip == TipPoruke::REGISTER_ACK) {
        k->spreman = p.telo.ack.status == StatusRegistracije::PRIHVACEN;
        s->duplih += k->spreman ? 0 : 1;
    } else if (p.tip == TipPoruke::REVOKE) {
        k->drzi = 0;
        ++s->opozvano;
    } else if (p.tip == TipPoruke::POWER_RESP) {
        if (!k->ceka || p.telo.resp.req_id != k->req_id) {
            s->greska = "visak odgovora";
        }
        k->ceka = false;
        k->drzi = p.telo.resp.snaga;
        const uint64_t cekanje = s->sada - k->poslat_u;
        s->najduze_cekanje = cekanje > s->najduze_cekanje ? cekanje : s->najduze_cekanje;
        s->poslednji_razlog = p.telo.resp.razlog;
        ++(p.telo.resp.odobreno != 0 ? s->odobreno : s->odbijeno);
    }
}

static void SimZatrazi(SimStablo* s, SimKanal* k, SnagaW snaga)
{
    Poruka p = Poruka_Napravi(TipPoruke::POWER_REQ);
    p.telo.req.req_id = ++k->req_id;
    p.telo.req.snaga = snaga;
    p.telo.req.rok_ms = Konst::ROK_UREDJAJA_MS;
    k->ceka = true;
    k->poslat_u = s->sada;
    SimNaVezu(s, &k->gore, p);
}

static void SimOtpusti(SimStablo* s, SimKanal* k)
{
    Poruka p = Poruka_Napravi(TipPoruke::RELEASE);
    p.telo.rel.req_id = k->req_id;
    k->drzi = 0;
    SimNaVezu(s, &k->gore, p);
}

/// Isporučuje dospele poruke jednog smera.
static void SimIsporuci(SimStablo* s, SimKanal* k, bool gore)
{
    Lista* smer = gore ? &k->gore : &k->dole;
    for (ListaCvor* c = Lista_Prvi(smer); c != nullptr; c = Lista_Prvi(smer)) {
        if (static_cast<const SimPaket*>(Lista_Vrednost(c))->kada > s->sada) {
            return;
        }
        SimPaket paket;
        Lista_Ukloni(smer, c, &paket);
        paket.p.veza = gore ? k->kod_roditelja : k->kod_deteta;
        if (gore && k->roditelj == 0) {
            SimIzvor(s, paket.p);
        } else if (gore) {
            SimObradi(s, k->roditelj, paket.p);
        } else if (k->id <= SIM_CVOROVA) {
            SimObradi(s, k->id, paket.p);
        } else {
            SimUredjaj(s, k, paket.p);
        }
    }
}

/// Isporučuje dospele najave.
static void SimNajave(SimStablo* s)
{
    ListaCvor* c = Lista_Prvi(&s->najave);
    while (c != nullptr) {
        ListaCvor* sledeci = Lista_Sledeci(c);
        if (static_cast<const SimPaket*>(Lista_Vrednost(c))->kada <= s->sada) {
            SimPaket paket;
            Lista_Ukloni(&s->najave, c, &paket);
            if (paket.p.tip == TipPoruke::POWER_RESP) {
                SimKanal* k = &s->kanal[0];
                if (k->ziv && k->kod_deteta.broj == paket.p.veza.broj) {
                    SimNaVezu(s, &k->dole, paket.p);
                }
            } else if (paket.cvor == 0) {
                SimIzvor(s, paket.p);
            } else {
                ++s->prijavljeno;
                SimObradi(s, paket.cvor, paket.p);
            }
            sledeci = Lista_Prvi(&s->najave);  // obrada je mogla da doda nove najave
        }
        c = sledeci;
    }
}

/// Da li je čvor `predak` iznad čvora `cvor` ili isti kao on.
static bool SimIznad(const SimStablo* s, uint32_t predak, uint32_t cvor)
{
    while (cvor != 0 && cvor != predak) {
        cvor = s->roditelj[cvor];
    }
    return cvor == predak;
}

/// Snaga koju uređaji stvarno drže ne sme preći budžet nijednog čvora ni snagu Izvora.
static void SimProveriBudzet(SimStablo* s)
{
    uint64_t zbir[SIM_CVOROVA + 1] = {};
    for (uint32_t i = SIM_CVOROVA; i < SIM_CVOROVA + s->uredjaja; ++i) {
        for (uint32_t c = 0; c <= SIM_CVOROVA; ++c) {
            zbir[c] += SimIznad(s, c, s->kanal[i].roditelj) ? s->kanal[i].drzi : 0;
        }
    }
    for (uint32_t c = 1; c <= SIM_CVOROVA; ++c) {
        if (zbir[c] > s->budzet[c]) {
            s->greska = "uredjaji drze vise od budzeta cvora";
        }
    }
    if (zbir[0] > s->ukupno) {
        s->greska = "uredjaji drze vise od snage Izvora";
    }
}

/// Jedan korak od 10 ms: najave, poruke, nove veze i TICK svakog čvora na 100 ms.
static void SimKorak(SimStablo* s)
{
    s->sada += 10;
    Karantin_SkiniIstekle(&s->karantin_izvora, s->sada);
    SimNajave(s);
    for (uint32_t i = 0; i < SIM_CVOROVA + s->uredjaja; ++i) {
        SimKanal* k = &s->kanal[i];
        if (k->ziv) {
            SimIsporuci(s, k, true);
            SimIsporuci(s, k, false);
            if ((k->prekid_deteta && Lista_Broj(&k->gore) == 0) ||
                (k->prekid_roditelja && Lista_Broj(&k->dole) == 0)) {
                SimPrekini(s, k);
            }
        } else if (k->povezi_u != 0 && k->povezi_u <= s->sada) {
            SimPovezi(s, k);
        }
    }
    for (uint32_t c = 1; c <= SIM_CVOROVA; ++c) {
        if ((s->sada / 10 + c * 3) % 10 == 0) {
            SimObradi(s, c, Poruka_Napravi(TipPoruke::TICK));
        }
    }
    SimProveriBudzet(s);
}

static void SimTeci(SimStablo* s, uint32_t ms)
{
    for (uint32_t t = 0; t < ms && s->greska == nullptr; t += 10) {
        SimKorak(s);
    }
}

/// Pravi stablo sa datim roditeljima, uređajima naizmenično na čvorovima `na_a` i `na_b`.
static bool SimPripremi(SimStablo* s, const uint32_t* roditelj, const SnagaW* budzet,
                        uint32_t uredjaja, uint32_t na_a, uint32_t na_b, uint32_t prag)
{
    memset(static_cast<void*>(s), 0, sizeof(SimStablo));
    s->sada = T0;
    s->slucajan = 2463534242U;
    s->uredjaja = uredjaja;
    s->ukupno = 250000;
    Karantin_Inicijalizuj(&s->karantin_izvora, Konst::KARANTIN_MS);
    bool ok = Red_Inicijalizuj(&s->izlaz, 256, 65536) &&
              Lista_Inicijalizuj(&s->najave, sizeof(SimPaket));
    for (uint32_t c = 1; c <= SIM_CVOROVA; ++c) {
        s->roditelj[c] = roditelj[c];
        s->budzet[c] = budzet[c];
        const ObradaPodesavanja pod = {c, budzet[c], prag, 0};
        ok = ok && Obrada_Inicijalizuj(&s->cvor[c], &pod);
    }
    for (uint32_t i = 0; i < SIM_KANALA; ++i) {
        SimKanal* k = &s->kanal[i];
        const uint32_t u = i - SIM_CVOROVA;
        k->id = i < SIM_CVOROVA ? i + 1 : 1000 + u;
        k->roditelj = i < SIM_CVOROVA ? roditelj[i + 1] : (u % 2 == 0 ? na_a : na_b);
        k->povezi_u = s->sada;
        ok = ok && Lista_Inicijalizuj(&k->gore, sizeof(SimPaket)) &&
             Lista_Inicijalizuj(&k->dole, sizeof(SimPaket));
    }
    return ok;
}

static void SimOslobodi(SimStablo* s)
{
    for (uint32_t c = 1; c <= SIM_CVOROVA; ++c) {
        Obrada_Oslobodi(&s->cvor[c]);
    }
    for (uint32_t i = 0; i < SIM_KANALA; ++i) {
        Lista_Oslobodi(&s->kanal[i].gore);
        Lista_Oslobodi(&s->kanal[i].dole);
    }
    Lista_Oslobodi(&s->najave);
    Karantin_Oslobodi(&s->karantin_izvora);
    Red_Oslobodi(&s->izlaz);
}

/// Posle smirivanja: sve veze rade, niko ne čeka, a U svakog čvora jednako je H njegove dece.
static const char* SimProveriKraj(const SimStablo* s)
{
    for (uint32_t c = 1; c <= SIM_CVOROVA; ++c) {
        const Obrada* o = &s->cvor[c];
        uint64_t rezerva_dece = 0;
        uint32_t dece = 0;
        for (uint32_t d = 1; d <= SIM_CVOROVA; ++d) {
            rezerva_dece += s->roditelj[d] == c ? s->cvor[d].H : 0;
            dece += s->roditelj[d] == c ? 1 : 0;
        }
        uint32_t uredjaja = 0;
        for (uint32_t i = SIM_CVOROVA; i < SIM_CVOROVA + s->uredjaja; ++i) {
            uredjaja += s->kanal[i].roditelj == c ? 1 : 0;
        }
        if (o->brojaci.prekrsaja != 0) return "prekrsaj invarijante";
        if (o->brojaci.gresaka_protokola != 0) return "greska protokola";
        if (o->stanje_roditelja != StanjeRegistracije::AKTIVNA) return "cvor nije povezan";
        if (o->R != 0 || o->W != 0) return "R ili W nije 0";
        if (o->U != rezerva_dece) return "U nije zbir H dece";
        if (HashMap_Broj(&o->odobrenja) != 0) return "ostalo je odobrenje";
        if (HashMap_Broj(&o->upiti) != 0) return "ostao je upit";
        if (Karantin_Broj(&o->karantin) != 0) return "ostao je karantin";
        if (o->br_dece != dece || o->br_uredjaja != uredjaja) return "pogresan broj klijenata";
        if (HashMap_Broj(&o->klijenti) != dece + uredjaja) return "visak klijenata";
    }
    if (s->izdato != s->cvor[1].H) return "Izvor i koren se ne slazu";
    // Po jedan ZATVORI za svaki DISCONNECT i PARENT_DOWN.
    return s->prijavljeno == s->zatvoreno ? nullptr : "broj ZATVORI";
}

/// Četiri nivoa agregatora i Izvor koji kasni 6 s. Svaki nivo dobija odbijanje pre nego što sam
/// odustane, a zakasnela snaga se vraća Izvoru.
TEST(Prekidi_RokNaCetiriNivoa)
{
    static SimStablo s;
    const uint32_t lanac[] = {0, 0, 1, 2, 3};
    const SnagaW budzet[] = {0, 100000, 100000, 100000, 100000};
    PROVERI(SimPripremi(&s, lanac, budzet, 1, 4, 4, 0));
    SimTeci(&s, 1000);
    SimKanal* uredjaj = &s.kanal[SIM_CVOROVA];
    PROVERI(uredjaj->spreman);

    s.kasni_procenat = 100;
    s.kasni_ms = 6000;
    SimZatrazi(&s, uredjaj, 10000);
    SimTeci(&s, 5500);
    PROVERI(s.greska == nullptr);
    PROVERI_JEDNAKO(1, s.odbijeno);
    PROVERI(s.najduze_cekanje <= Konst::ROK_UREDJAJA_MS);
    PROVERI(s.poslednji_razlog == Razlog::ODOZGO);
    PROVERI_JEDNAKO(1, s.cvor[1].brojaci.isteklih_upita);
    for (uint32_t c = 2; c <= SIM_CVOROVA; ++c) {
        PROVERI_JEDNAKO(0, s.cvor[c].brojaci.isteklih_upita);
    }
    PROVERI_JEDNAKO(10000, s.izdato);

    SimTeci(&s, 1500);
    PROVERI_JEDNAKO(0, s.izdato);
    PROVERI_JEDNAKO(1, s.vraceno_izvoru);
    PROVERI(SimProveriKraj(&s) == nullptr);
    SimOslobodi(&s);
}

/// Pet minuta rada sa nasumičnim prekidima veza i Izvorom koji ponekad kasni.
static const char* SimSaPrekidima(uint32_t prag)
{
    static SimStablo s;
    const uint32_t grane[] = {0, 0, 1, 1, 3};
    const SnagaW budzet[] = {0, 200000, 120000, 100000, 60000};
    if (!SimPripremi(&s, grane, budzet, SIM_UREDJAJA, 2, 4, prag)) {
        return "priprema";
    }
    s.kasni_procenat = 3;
    s.kasni_ms = 7000;
    for (uint32_t korak = 0; korak < 30000 && s.greska == nullptr; ++korak) {
        for (uint32_t i = SIM_CVOROVA; i < SIM_KANALA; ++i) {
            SimKanal* k = &s.kanal[i];
            if (k->ziv && k->spreman && !k->ceka && SimSlucajan(&s, 50) == 0) {
                if (k->drzi > 0) {
                    SimOtpusti(&s, k);
                } else {
                    SimZatrazi(&s, k, 1000 + SimSlucajan(&s, 14000));
                }
            }
        }
        if (SimSlucajan(&s, 300) == 0) {
            // Trećina prekida pogađa vezu između čvorova.
            const uint32_t i = SimSlucajan(&s, 3) == 0 ? SimSlucajan(&s, SIM_CVOROVA)
                                                       : SimSlucajan(&s, SIM_KANALA);
            if (s.kanal[i].ziv) {
                SimPrekini(&s, &s.kanal[i]);
            }
        }
        SimKorak(&s);
    }

    // Smirivanje: nema novih zahteva ni prekida, a uređaji vraćaju sve što drže.
    for (uint32_t korak = 0; korak < 2000 && s.greska == nullptr; ++korak) {
        for (uint32_t i = SIM_CVOROVA; i < SIM_KANALA; ++i) {
            if (s.kanal[i].ziv && s.kanal[i].drzi > 0) {
                SimOtpusti(&s, &s.kanal[i]);
            }
        }
        SimKorak(&s);
    }
    const char* greska = s.greska != nullptr ? s.greska : SimProveriKraj(&s);
    if (greska == nullptr) {
        uint64_t istekli = 0;
        for (uint32_t c = 1; c <= SIM_CVOROVA; ++c) {
            istekli += s.cvor[c].brojaci.isteklih_upita;
        }
        // Test vredi samo ako su se svi slučajevi zaista desili.
        if (s.odobreno < 1000 || s.odbijeno < 1000 || s.opozvano < 100 || s.prekida < 50 ||
            s.duplih == 0 || istekli == 0) {
            greska = "simulacija nije pokrila sve slucajeve";
        } else if (s.najduze_cekanje > Konst::CEKANJE_UREDJAJA_MS) {
            greska = "odgovor stigao posle roka uredjaja";
        }
    }
    SimOslobodi(&s);
    return greska;
}

TEST(Prekidi_SimulacijaBezRezerve)
{
    const char* greska = SimSaPrekidima(0);
    if (greska != nullptr) {
        TestOkvir_Neuspeh(__FILE__, __LINE__, greska);
    }
}

TEST(Prekidi_SimulacijaSaRezervom)
{
    const char* greska = SimSaPrekidima(30);
    if (greska != nullptr) {
        TestOkvir_Neuspeh(__FILE__, __LINE__, greska);
    }
}
