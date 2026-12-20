#include "platforma.h"

#include "konstante.h"
#include "obrada.h"
#include "test_okvir.h"

#include <stdio.h>
#include <string.h>

// Testovi rade bez mreže i niti: događaj i vreme zadaje test, a odgovori se čitaju iz izlaznog
// reda. Vreme je broj, pa rokovi ne traže stvarno čekanje.

static const uint64_t T0 = 1000000;
static const uint32_t ID_CVORA = 7;

static const IdVeze RODITELJ = {10, 1};
static const IdVeze UREDJAJ_A = {20, 2};
static const IdVeze UREDJAJ_B = {30, 3};
static const IdVeze DETE = {40, 4};

/// Čvor sa svojim izlaznim redom i satom.
struct Ispitni {
    Obrada   o;
    Red      izlaz;
    uint64_t sada;
};

static bool Pripremi(Ispitni* c, SnagaW budzet, uint32_t prag_procenat)
{
    const ObradaPodesavanja pod = {ID_CVORA, budzet, prag_procenat, 1000};
    c->sada = T0;
    if (!Obrada_Inicijalizuj(&c->o, &pod)) {
        return false;
    }
    if (!Red_Inicijalizuj(&c->izlaz, 64, 65536)) {
        Obrada_Oslobodi(&c->o);
        return false;
    }
    return true;
}

static void Oslobodi(Ispitni* c)
{
    Obrada_Oslobodi(&c->o);
    Red_Oslobodi(&c->izlaz);
}

static void Obradi(Ispitni* c, Poruka* p, const IdVeze& veza)
{
    p->veza = veza;
    p->vreme_prijema_ms = c->sada;
    Obrada_Obradi(&c->o, p, c->sada, &c->izlaz);
}

static void Dogadjaj(Ispitni* c, TipPoruke tip, const IdVeze& veza)
{
    Poruka p = Poruka_Napravi(tip);
    Obradi(c, &p, veza);
}

static void Registruj(Ispitni* c, const IdVeze& veza, Uloga uloga, uint32_t id, SnagaW budzet)
{
    Poruka p = Poruka_Napravi(TipPoruke::REGISTER);
    p.telo.reg.tip_klijenta = uloga;
    p.telo.reg.id = id;
    p.telo.reg.budzet = budzet;
    Obradi(c, &p, veza);
}

static void Ack(Ispitni* c, const IdVeze& veza, StatusRegistracije status, uint32_t parent_id)
{
    Poruka p = Poruka_Napravi(TipPoruke::REGISTER_ACK);
    p.telo.ack.status = status;
    p.telo.ack.parent_id = parent_id;
    Obradi(c, &p, veza);
}

static void Zatrazi(Ispitni* c, const IdVeze& veza, uint32_t req_id, SnagaW snaga, uint32_t rok_ms)
{
    Poruka p = Poruka_Napravi(TipPoruke::POWER_REQ);
    p.telo.req.req_id = req_id;
    p.telo.req.snaga = snaga;
    p.telo.req.rok_ms = rok_ms;
    Obradi(c, &p, veza);
}

static void Odgovor(Ispitni* c, uint32_t req_id, SnagaW odobreno)
{
    Poruka p = Poruka_Napravi(TipPoruke::POWER_RESP);
    p.telo.resp.req_id = req_id;
    p.telo.resp.odobreno = odobreno > 0 ? 1 : 0;
    p.telo.resp.razlog = odobreno > 0 ? Razlog::OK : Razlog::BUDZET;
    p.telo.resp.snaga = odobreno;
    Obradi(c, &p, RODITELJ);
}

static void Vrati(Ispitni* c, const IdVeze& veza, uint32_t req_id, SnagaW snaga)
{
    Poruka p = Poruka_Napravi(TipPoruke::RELEASE);
    p.telo.rel.req_id = req_id;
    p.telo.rel.snaga = snaga;
    Obradi(c, &p, veza);
}

static bool Prazan(Ispitni* c)
{
    return Red_Broj(&c->izlaz) == 0;
}

static void IsprazniIzlaz(Ispitni* c)
{
    Poruka p;
    while (Red_Uzmi(&c->izlaz, &p, 0) == IshodReda::Preuzeto) {
    }
}

/// Da li je sledeća izlazna poruka datog tipa i za datu vezu. Poruka se kopira u *p.
static bool Sledeca(Ispitni* c, TipPoruke tip, const IdVeze& veza, Poruka* p)
{
    return Red_Uzmi(&c->izlaz, p, 0) == IshodReda::Preuzeto && p->tip == tip &&
           p->veza.soket == veza.soket && p->veza.broj == veza.broj;
}

/// Sledeća poruka je odgovor klijentu sa datim razlogom (OK = odobreno ceo iznos `snaga`).
static bool Odgovoreno(Ispitni* c, const IdVeze& veza, uint32_t req_id, Razlog razlog, SnagaW snaga)
{
    Poruka p;
    return Sledeca(c, TipPoruke::POWER_RESP, veza, &p) && p.telo.resp.req_id == req_id &&
           p.telo.resp.razlog == razlog && p.telo.resp.snaga == snaga &&
           p.telo.resp.odobreno == (razlog == Razlog::OK ? 1 : 0);
}

/// Sledeća poruka je upit roditelju.
static bool Upitano(Ispitni* c, uint32_t up_req_id, SnagaW snaga, uint32_t rok_ms)
{
    Poruka p;
    return Sledeca(c, TipPoruke::POWER_REQ, RODITELJ, &p) && p.telo.req.req_id == up_req_id &&
           p.telo.req.snaga == snaga && p.telo.req.rok_ms == rok_ms;
}

/// Sledeća poruka je povrat viška roditelju.
static bool Vraceno(Ispitni* c, SnagaW snaga)
{
    Poruka p;
    return Sledeca(c, TipPoruke::RELEASE, RODITELJ, &p) && p.telo.rel.req_id == 0 &&
           p.telo.rel.snaga == snaga;
}

/// Očekivano stanje, uz potpunu proveru invarijanti i u Release verziji.
static bool Stanje(Ispitni* c, uint64_t H, uint64_t U, uint64_t R, uint64_t W)
{
    return c->o.H == H && c->o.U == U && c->o.R == R && c->o.W == W &&
           c->o.brojaci.prekrsaja == 0 && Obrada_ProveriInvarijante(&c->o);
}

/// Čvor sa potvrđenim roditeljem, uređajima A i B i podređenim agregatorom. Izlaz je prazan.
static bool PripremiPovezan(Ispitni* c, SnagaW budzet, uint32_t prag_procenat)
{
    if (!Pripremi(c, budzet, prag_procenat)) {
        return false;
    }
    Dogadjaj(c, TipPoruke::PARENT_UP, RODITELJ);
    Ack(c, RODITELJ, StatusRegistracije::PRIHVACEN, 3);
    Registruj(c, UREDJAJ_A, Uloga::UREDJAJ, 1001, 0);
    Registruj(c, UREDJAJ_B, Uloga::UREDJAJ, 1002, 0);
    Registruj(c, DETE, Uloga::AGREGATOR, 9, 50000);
    IsprazniIzlaz(c);
    return c->o.br_uredjaja == 2 && c->o.br_dece == 1;
}

// ---------------------------------------------------------------------------------------------
// Registracija
// ---------------------------------------------------------------------------------------------

/// Dete dobija potvrdu sa ID-jem roditelja, a dupli ID odbijanje i prekid samo nove veze.
TEST(Obrada_Registracija)
{
    Ispitni c;
    PROVERI(Pripremi(&c, 100000, 30));
    Registruj(&c, UREDJAJ_A, Uloga::UREDJAJ, 1001, 0);
    Poruka p;
    PROVERI(Sledeca(&c, TipPoruke::REGISTER_ACK, UREDJAJ_A, &p));
    PROVERI(p.telo.ack.status == StatusRegistracije::PRIHVACEN);
    PROVERI_JEDNAKO(ID_CVORA, p.telo.ack.parent_id);

    Registruj(&c, UREDJAJ_B, Uloga::UREDJAJ, 1001, 0);
    PROVERI(Sledeca(&c, TipPoruke::REGISTER_ACK, UREDJAJ_B, &p));
    PROVERI(p.telo.ack.status == StatusRegistracije::DUPLI_ID);
    PROVERI(Sledeca(&c, TipPoruke::PREKINI, UREDJAJ_B, &p));

    // Agregator ne može da bude dete samom sebi.
    Registruj(&c, DETE, Uloga::AGREGATOR, ID_CVORA, 50000);
    PROVERI(Sledeca(&c, TipPoruke::REGISTER_ACK, DETE, &p));
    PROVERI(p.telo.ack.status == StatusRegistracije::DUPLI_ID);
    PROVERI(Sledeca(&c, TipPoruke::PREKINI, DETE, &p));

    PROVERI(Prazan(&c));
    PROVERI_JEDNAKO(1, c.o.br_uredjaja);
    PROVERI_JEDNAKO(0, c.o.br_dece);
    Oslobodi(&c);
}

/// Poruke primljene posle odbijenog REGISTER-a ne smeju ponovo da aktiviraju istu vezu.
TEST(Obrada_OdbijenaVezaOstajeIskljucena)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 100));
    Zatrazi(&c, UREDJAJ_A, 1, 100000, 5000);
    PROVERI(Upitano(&c, 1, 100000, 4700));
    Odgovor(&c, 1, 100000);
    PROVERI(Odgovoreno(&c, UREDJAJ_A, 1, Razlog::OK, 100000));
    Vrati(&c, UREDJAJ_A, 1, 0);

    const IdVeze odbijena = {50, 5};
    Registruj(&c, odbijena, Uloga::UREDJAJ, 1001, 0);
    Poruka p;
    PROVERI(Sledeca(&c, TipPoruke::REGISTER_ACK, odbijena, &p));
    PROVERI(p.telo.ack.status == StatusRegistracije::DUPLI_ID);
    PROVERI(Sledeca(&c, TipPoruke::PREKINI, odbijena, &p));
    Registruj(&c, odbijena, Uloga::UREDJAJ, 1003, 0);
    Zatrazi(&c, odbijena, 1, 100000, 5000);
    PROVERI(Prazan(&c));
    PROVERI_JEDNAKO(2, c.o.br_uredjaja);
    PROVERI(Stanje(&c, 100000, 0, 0, 0));
    Zatrazi(&c, UREDJAJ_B, 1, 100000, 5000);
    PROVERI(Odgovoreno(&c, UREDJAJ_B, 1, Razlog::OK, 100000));
    Oslobodi(&c);
}

/// ID van opsega uloge, uređaj sa budžetom i druga registracija na istoj vezi prekidaju vezu.
TEST(Obrada_NeispravnaRegistracija)
{
    Ispitni c;
    PROVERI(Pripremi(&c, 100000, 30));
    Poruka p;
    const IdVeze los_id = {50, 5}, los_budzet = {60, 6}, van_opsega = {70, 7};
    Registruj(&c, los_id, Uloga::UREDJAJ, 999, 0);
    PROVERI(Sledeca(&c, TipPoruke::PREKINI, los_id, &p));
    Registruj(&c, los_id, Uloga::UREDJAJ, 1001, 0);
    PROVERI(Prazan(&c));
    Registruj(&c, los_budzet, Uloga::UREDJAJ, 1001, 5);
    PROVERI(Sledeca(&c, TipPoruke::PREKINI, los_budzet, &p));
    Registruj(&c, DETE, Uloga::AGREGATOR, 0, 5000);
    PROVERI(Sledeca(&c, TipPoruke::PREKINI, DETE, &p));
    Registruj(&c, van_opsega, Uloga::AGREGATOR, 1000, 5000);
    PROVERI(Sledeca(&c, TipPoruke::PREKINI, van_opsega, &p));
    PROVERI_JEDNAKO(0, c.o.br_uredjaja + c.o.br_dece);

    Registruj(&c, UREDJAJ_A, Uloga::UREDJAJ, 1001, 0);
    PROVERI(Sledeca(&c, TipPoruke::REGISTER_ACK, UREDJAJ_A, &p));
    Registruj(&c, UREDJAJ_A, Uloga::UREDJAJ, 1002, 0);
    PROVERI(Sledeca(&c, TipPoruke::PREKINI, UREDJAJ_A, &p));
    Registruj(&c, UREDJAJ_A, Uloga::UREDJAJ, 1001, 0);  // veza se već prekida
    PROVERI_JEDNAKO(0, c.o.br_uredjaja);
    PROVERI_JEDNAKO(5, c.o.brojaci.gresaka_protokola);
    PROVERI(Prazan(&c));
    Oslobodi(&c);
}

/// Klijent isključen zbog greške ne zauzima ID, a njegova snaga ostaje uračunata u U.
TEST(Obrada_PonovnaPrijavaIskljucenog)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 100));
    Zatrazi(&c, UREDJAJ_A, 1, 10000, 5000);
    Odgovor(&c, 1, 10000);
    Zatrazi(&c, UREDJAJ_A, 1, 10000, 5000);  // ponovljen req_id
    IsprazniIzlaz(&c);
    PROVERI_JEDNAKO(1, c.o.br_uredjaja);

    const IdVeze nova = {50, 9};
    Registruj(&c, nova, Uloga::UREDJAJ, 1001, 0);
    Poruka p;
    PROVERI(Sledeca(&c, TipPoruke::REGISTER_ACK, nova, &p));
    PROVERI(p.telo.ack.status == StatusRegistracije::PRIHVACEN);
    PROVERI(Prazan(&c));
    PROVERI_JEDNAKO(2, c.o.br_uredjaja);
    PROVERI(Stanje(&c, 10000, 10000, 0, 0));
    Oslobodi(&c);
}

/// REGISTER sa veze ka roditelju ne pravi od roditelja dete, ni pre ni posle REGISTER_ACK.
TEST(Obrada_RegisterOdRoditelja)
{
    Ispitni c;
    PROVERI(Pripremi(&c, 100000, 100));
    Dogadjaj(&c, TipPoruke::PARENT_UP, RODITELJ);
    Registruj(&c, RODITELJ, Uloga::AGREGATOR, 3, 50000);
    Ack(&c, RODITELJ, StatusRegistracije::PRIHVACEN, 3);
    Registruj(&c, RODITELJ, Uloga::UREDJAJ, 1001, 0);
    PROVERI(Prazan(&c));
    PROVERI_JEDNAKO(0, HashMap_Broj(&c.o.klijenti));
    PROVERI_JEDNAKO(0, c.o.br_uredjaja + c.o.br_dece);
    PROVERI_JEDNAKO(2, c.o.brojaci.gresaka_protokola);
    PROVERI(c.o.stanje_roditelja == StanjeRegistracije::AKTIVNA);

    Registruj(&c, UREDJAJ_A, Uloga::UREDJAJ, 1001, 0);
    Poruka p;
    PROVERI(Sledeca(&c, TipPoruke::REGISTER_ACK, UREDJAJ_A, &p));
    PROVERI(p.telo.ack.status == StatusRegistracije::PRIHVACEN);
    Oslobodi(&c);
}

/// Pre registracije, i sa stare veze sa istim soketom, zahtev ne menja budžet i nema odgovor.
TEST(Obrada_ZahtevNeregistrovaneVeze)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 30));
    const IdVeze nova = {50, 9};
    const IdVeze stara = {UREDJAJ_A.soket, 1};
    Zatrazi(&c, nova, 1, 1000, 5000);
    Zatrazi(&c, stara, 1, 1000, 5000);
    Vrati(&c, stara, 1, 0);
    PROVERI(Prazan(&c));
    PROVERI(Stanje(&c, 0, 0, 0, 0));
    PROVERI_JEDNAKO(3, c.o.brojaci.gresaka_protokola);
    Oslobodi(&c);
}

/// Upit naviše sme tek posle uspešnog REGISTER_ACK na trenutnoj vezi.
TEST(Obrada_RoditeljAktivanTekPosleAck)
{
    Ispitni c;
    PROVERI(Pripremi(&c, 100000, 30));
    Registruj(&c, UREDJAJ_A, Uloga::UREDJAJ, 1001, 0);
    IsprazniIzlaz(&c);

    Zatrazi(&c, UREDJAJ_A, 1, 1000, 5000);
    PROVERI(Odgovoreno(&c, UREDJAJ_A, 1, Razlog::BEZ_RODITELJA, 0));
    Dogadjaj(&c, TipPoruke::PARENT_UP, RODITELJ);
    Zatrazi(&c, UREDJAJ_A, 2, 1000, 5000);
    PROVERI(Odgovoreno(&c, UREDJAJ_A, 2, Razlog::BEZ_RODITELJA, 0));

    const IdVeze stara = {RODITELJ.soket, 77};
    Ack(&c, stara, StatusRegistracije::PRIHVACEN, 3);
    Zatrazi(&c, UREDJAJ_A, 3, 1000, 5000);
    PROVERI(Odgovoreno(&c, UREDJAJ_A, 3, Razlog::BEZ_RODITELJA, 0));
    Ack(&c, RODITELJ, StatusRegistracije::DUPLI_ID, 3);
    Zatrazi(&c, UREDJAJ_A, 4, 1000, 5000);
    PROVERI(Odgovoreno(&c, UREDJAJ_A, 4, Razlog::BEZ_RODITELJA, 0));
    PROVERI_JEDNAKO(1, c.o.brojaci.odbijenih_registracija);

    Ack(&c, RODITELJ, StatusRegistracije::PRIHVACEN, 3);
    Zatrazi(&c, UREDJAJ_A, 5, 1000, 5000);
    PROVERI(Odgovoreno(&c, UREDJAJ_A, 5, Razlog::BEZ_RODITELJA, 0));

    const IdVeze nova = {60, 6};
    Dogadjaj(&c, TipPoruke::PARENT_UP, nova);
    Ack(&c, nova, StatusRegistracije::PRIHVACEN, 3);
    PROVERI_JEDNAKO(3, c.o.parent_id);
    Zatrazi(&c, UREDJAJ_A, 6, 1000, 5000);
    Poruka p;
    PROVERI(Sledeca(&c, TipPoruke::POWER_REQ, nova, &p));
    PROVERI_JEDNAKO(1, p.telo.req.req_id);
    PROVERI_JEDNAKO(1000, p.telo.req.snaga);
    PROVERI_JEDNAKO(4700, p.telo.req.rok_ms);
    PROVERI(Stanje(&c, 0, 0, 1000, 1000));
    Oslobodi(&c);
}

// ---------------------------------------------------------------------------------------------
// Zahtevi
// ---------------------------------------------------------------------------------------------

/// Put do roditelja, zatim odobrenje iz lokalnog H bez novog upita.
TEST(Obrada_PrekoRoditeljaPaLokalno)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 100));
    Zatrazi(&c, UREDJAJ_A, 1, 60000, 5000);
    PROVERI(Upitano(&c, 1, 60000, 4700));
    PROVERI(Prazan(&c));
    PROVERI(Stanje(&c, 0, 0, 60000, 60000));

    Odgovor(&c, 1, 60000);
    PROVERI(Odgovoreno(&c, UREDJAJ_A, 1, Razlog::OK, 60000));
    PROVERI(Stanje(&c, 60000, 60000, 0, 0));

    Vrati(&c, UREDJAJ_A, 1, 0);
    PROVERI(Prazan(&c));
    PROVERI(Stanje(&c, 60000, 0, 0, 0));
    Zatrazi(&c, UREDJAJ_B, 1, 45000, 5000);
    PROVERI(Odgovoreno(&c, UREDJAJ_B, 1, Razlog::OK, 45000));
    PROVERI(Stanje(&c, 60000, 45000, 0, 0));
    PROVERI(Prazan(&c));
    Oslobodi(&c);
}

/// Primer iz podele rada: B = 100 kW, dva zahteva po 60 kW. Drugi se odbija dok prvi čeka.
TEST(Obrada_DvaPoSezdeset)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 30));
    Zatrazi(&c, UREDJAJ_A, 1, 60000, 5000);
    Zatrazi(&c, UREDJAJ_B, 1, 60000, 5000);
    PROVERI(Upitano(&c, 1, 60000, 4700));
    PROVERI(Odgovoreno(&c, UREDJAJ_B, 1, Razlog::BUDZET, 0));
    PROVERI(Stanje(&c, 0, 0, 60000, 60000));
    Oslobodi(&c);
}

/// Primer iz podele rada: R = 60 kW, U = W = H = 0. Zahtev od 40 kW ima deficit 0, pa čeka bez
/// novog upita, a višak iz odgovora se vraća.
TEST(Obrada_PokrivenRanijimUpitom)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 0));
    const UpitNavise upit = {60000, T0 + 5000};
    PROVERI(HashMap_Dodaj(&c.o.upiti, 1, &upit) != nullptr);
    c.o.R = 60000;
    c.o.poslednji_up_req_id = 1;

    Zatrazi(&c, UREDJAJ_A, 1, 40000, 5000);
    PROVERI(Prazan(&c));
    PROVERI(Stanje(&c, 0, 0, 60000, 40000));
    Odgovor(&c, 1, 60000);
    PROVERI(Odgovoreno(&c, UREDJAJ_A, 1, Razlog::OK, 40000));
    PROVERI(Vraceno(&c, 20000));
    PROVERI(Stanje(&c, 40000, 40000, 0, 0));
    PROVERI_JEDNAKO(0, c.o.brojaci.upita);
    PROVERI(c.o.trag.zapisi[0].cekao);
    PROVERI_JEDNAKO(0, c.o.trag.zapisi[0].up_req_id);
    Oslobodi(&c);
}

/// Primer iz podele rada: posle povrata svih 60 kW nov zahtev mora naviše.
TEST(Obrada_PosleVracanjaPonovoNavise)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 0));
    Zatrazi(&c, UREDJAJ_A, 1, 60000, 5000);
    Odgovor(&c, 1, 60000);
    PROVERI(Upitano(&c, 1, 60000, 4700));
    PROVERI(Odgovoreno(&c, UREDJAJ_A, 1, Razlog::OK, 60000));

    Vrati(&c, UREDJAJ_A, 1, 0);
    PROVERI(Vraceno(&c, 60000));
    PROVERI(Stanje(&c, 0, 0, 0, 0));
    Zatrazi(&c, UREDJAJ_A, 2, 1000, 5000);
    PROVERI(Upitano(&c, 2, 1000, 4700));
    Oslobodi(&c);
}

/// Upit traži samo deficit. Mali zahtev ne preskače veliki koji već čeka, a odobrava se redom.
TEST(Obrada_FifoBezPreskakanja)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 100));
    Zatrazi(&c, DETE, 1, 30000, 5000);
    Odgovor(&c, 1, 30000);
    Vrati(&c, DETE, 0, 30000);
    PROVERI(Upitano(&c, 1, 30000, 4700));
    PROVERI(Odgovoreno(&c, DETE, 1, Razlog::OK, 30000));
    PROVERI(Stanje(&c, 30000, 0, 0, 0));

    Zatrazi(&c, UREDJAJ_A, 1, 50000, 5000);
    PROVERI(Upitano(&c, 2, 20000, 4700));
    Zatrazi(&c, UREDJAJ_B, 1, 10000, 5000);  // staje u H = 30 kW, ali A čeka pre njega
    PROVERI(Upitano(&c, 3, 10000, 4700));
    PROVERI(Stanje(&c, 30000, 0, 30000, 60000));

    Odgovor(&c, 3, 10000);
    PROVERI(Prazan(&c));
    Odgovor(&c, 2, 20000);
    PROVERI(Odgovoreno(&c, UREDJAJ_A, 1, Razlog::OK, 50000));
    PROVERI(Odgovoreno(&c, UREDJAJ_B, 1, Razlog::OK, 10000));
    PROVERI(Stanje(&c, 60000, 60000, 0, 0));
    Oslobodi(&c);
}

/// Kada roditelj odbije upit, zahtevi se odbijaju sa kraja, samo dok preostalo nije pokriveno.
TEST(Obrada_OdbijanjeSaKraja)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 100));
    Zatrazi(&c, UREDJAJ_A, 1, 20000, 5000);
    Zatrazi(&c, UREDJAJ_B, 1, 30000, 5000);
    Zatrazi(&c, DETE, 1, 10000, 5000);
    PROVERI(Upitano(&c, 1, 20000, 4700));
    PROVERI(Upitano(&c, 2, 30000, 4700));
    PROVERI(Upitano(&c, 3, 10000, 4700));

    Odgovor(&c, 1, 0);
    PROVERI(Odgovoreno(&c, DETE, 1, Razlog::ODOZGO, 0));
    PROVERI(Odgovoreno(&c, UREDJAJ_B, 1, Razlog::ODOZGO, 0));
    PROVERI(Prazan(&c));
    PROVERI(Stanje(&c, 0, 0, 40000, 20000));

    Odgovor(&c, 2, 15000);  // delimično odobrenje nije dovoljno za zahtev od 20 kW
    PROVERI(Prazan(&c));
    Odgovor(&c, 3, 10000);
    PROVERI(Odgovoreno(&c, UREDJAJ_A, 1, Razlog::OK, 20000));
    PROVERI(Stanje(&c, 25000, 20000, 0, 0));
    Oslobodi(&c);
}

/// Upit naviše traži najmanje 600 ms preostalog vremena. Čekanje u ulaznom redu se računa.
TEST(Obrada_RokUpita)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 100));
    Zatrazi(&c, UREDJAJ_A, 1, 1000, 599);
    PROVERI(Odgovoreno(&c, UREDJAJ_A, 1, Razlog::ROK, 0));
    Zatrazi(&c, UREDJAJ_A, 2, 1000, 600);
    PROVERI(Upitano(&c, 1, 1000, 300));

    Poruka p = Poruka_Napravi(TipPoruke::POWER_REQ);
    p.veza = UREDJAJ_B;
    p.vreme_prijema_ms = T0;
    p.telo.req.req_id = 1;
    p.telo.req.snaga = 2000;
    p.telo.req.rok_ms = 5000;
    Obrada_Obradi(&c.o, &p, T0 + 400, &c.izlaz);
    PROVERI(Upitano(&c, 2, 2000, 4300));

    p.telo.req.req_id = 2;
    Obrada_Obradi(&c.o, &p, T0 + 5001, &c.izlaz);
    PROVERI(Odgovoreno(&c, UREDJAJ_B, 2, Razlog::ROK, 0));
    PROVERI(Stanje(&c, 0, 0, 3000, 3000));
    Oslobodi(&c);
}

/// Odgovor koji stigne posle roka zahteva, a pre TICK-a, ne sme da ga odobri.
TEST(Obrada_RokPreOdobrenja)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 0));
    Zatrazi(&c, UREDJAJ_A, 1, 10000, 1000);
    Zatrazi(&c, UREDJAJ_B, 1, 5000, 5000);
    PROVERI(Upitano(&c, 1, 10000, 700));
    PROVERI(Upitano(&c, 2, 5000, 4700));

    c.sada = T0 + 1001;
    Odgovor(&c, 1, 10000);
    PROVERI(Odgovoreno(&c, UREDJAJ_A, 1, Razlog::ROK, 0));
    PROVERI(Odgovoreno(&c, UREDJAJ_B, 1, Razlog::OK, 5000));
    PROVERI(Vraceno(&c, 5000));
    PROVERI(Stanje(&c, 5000, 5000, 5000, 0));
    Odgovor(&c, 2, 5000);
    PROVERI(Vraceno(&c, 5000));
    PROVERI(Stanje(&c, 5000, 5000, 0, 0));

    // Tačno na isteku roka odobrenje još važi.
    c.sada = T0 + 10000;
    Zatrazi(&c, UREDJAJ_A, 2, 1000, 1000);
    PROVERI(Upitano(&c, 3, 1000, 700));
    c.sada += 1000;
    Odgovor(&c, 3, 1000);
    PROVERI(Odgovoreno(&c, UREDJAJ_A, 2, Razlog::OK, 1000));
    Oslobodi(&c);
}

/// Istekao zahtev se ne odobrava ni kada bi stao u lokalno H.
TEST(Obrada_RokLokalnogOdobrenja)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 100));
    Zatrazi(&c, UREDJAJ_A, 1, 10000, 5000);
    Odgovor(&c, 1, 10000);
    Vrati(&c, UREDJAJ_A, 1, 0);
    IsprazniIzlaz(&c);

    Poruka p = Poruka_Napravi(TipPoruke::POWER_REQ);
    p.veza = UREDJAJ_A;
    p.vreme_prijema_ms = T0;
    p.telo.req.req_id = 2;
    p.telo.req.snaga = 1000;
    p.telo.req.rok_ms = 100;
    Obrada_Obradi(&c.o, &p, T0 + 101, &c.izlaz);
    PROVERI(Odgovoreno(&c, UREDJAJ_A, 2, Razlog::ROK, 0));
    PROVERI(Stanje(&c, 10000, 0, 0, 0));
    Oslobodi(&c);
}

/// Snaga 0 se odbija, a ponovljen req_id prekida vezu i ne daje drugo odobrenje.
TEST(Obrada_NeispravanZahtev)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 100));
    Zatrazi(&c, UREDJAJ_A, 1, 0, 5000);
    PROVERI(Odgovoreno(&c, UREDJAJ_A, 1, Razlog::BUDZET, 0));
    Zatrazi(&c, UREDJAJ_A, 2, 1000, 5000);
    PROVERI(Upitano(&c, 1, 1000, 4700));
    Odgovor(&c, 1, 1000);
    PROVERI(Odgovoreno(&c, UREDJAJ_A, 2, Razlog::OK, 1000));

    Zatrazi(&c, UREDJAJ_A, 2, 1000, 5000);
    Poruka p;
    PROVERI(Sledeca(&c, TipPoruke::PREKINI, UREDJAJ_A, &p));
    Zatrazi(&c, UREDJAJ_A, 3, 1000, 5000);  // do DISCONNECT-a se poruke te veze odbacuju
    Vrati(&c, UREDJAJ_A, 2, 0);
    PROVERI(Prazan(&c));
    PROVERI(Stanje(&c, 1000, 1000, 0, 0));
    Oslobodi(&c);
}

/// Najveće vrednosti uint32: zbir ne prelazi na malu vrednost i ne probija B.
TEST(Obrada_GranicneVrednosti)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, UINT32_MAX, 100));
    Zatrazi(&c, UREDJAJ_A, 1, UINT32_MAX, UINT32_MAX);
    PROVERI(Upitano(&c, 1, UINT32_MAX, UINT32_MAX - 300));
    Zatrazi(&c, UREDJAJ_B, 1, 1, 5000);
    PROVERI(Odgovoreno(&c, UREDJAJ_B, 1, Razlog::BUDZET, 0));
    Odgovor(&c, 1, UINT32_MAX);
    PROVERI(Odgovoreno(&c, UREDJAJ_A, 1, Razlog::OK, UINT32_MAX));
    Zatrazi(&c, UREDJAJ_B, 2, UINT32_MAX, 5000);
    PROVERI(Odgovoreno(&c, UREDJAJ_B, 2, Razlog::BUDZET, 0));
    PROVERI(Stanje(&c, UINT32_MAX, UINT32_MAX, 0, 0));
    Vrati(&c, UREDJAJ_A, 1, 0);
    PROVERI(Stanje(&c, UINT32_MAX, 0, 0, 0));
    Oslobodi(&c);
}

// ---------------------------------------------------------------------------------------------
// Odgovori roditelja i vraćanje snage
// ---------------------------------------------------------------------------------------------

/// Nepoznat i ponovljen odgovor ne menjaju budžet, a odobrenje veće od traženog prekida vezu.
TEST(Obrada_NeispravanOdgovor)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 100));
    Zatrazi(&c, UREDJAJ_A, 1, 10000, 5000);
    PROVERI(Upitano(&c, 1, 10000, 4700));
    Odgovor(&c, 99, 10000);
    PROVERI(Stanje(&c, 0, 0, 10000, 10000));
    Odgovor(&c, 1, 10000);
    Odgovor(&c, 1, 10000);
    PROVERI(Odgovoreno(&c, UREDJAJ_A, 1, Razlog::OK, 10000));
    PROVERI(Prazan(&c));
    PROVERI(Stanje(&c, 10000, 10000, 0, 0));
    PROVERI_JEDNAKO(2, c.o.brojaci.gresaka_protokola);

    Zatrazi(&c, UREDJAJ_A, 2, 10000, 5000);
    PROVERI(Upitano(&c, 2, 10000, 4700));
    Odgovor(&c, 2, 10001);
    Poruka p;
    PROVERI(Sledeca(&c, TipPoruke::PREKINI, RODITELJ, &p));
    PROVERI(Odgovoreno(&c, UREDJAJ_A, 2, Razlog::ODOZGO, 0));
    PROVERI(Stanje(&c, 10000, 10000, 0, 0));

    // Veza se gasi, pa nema novih upita. Obećana snaga ostaje kod uređaja.
    Zatrazi(&c, UREDJAJ_A, 3, 5000, 5000);
    PROVERI(Odgovoreno(&c, UREDJAJ_A, 3, Razlog::BEZ_RODITELJA, 0));
    PROVERI(Prazan(&c));
    Oslobodi(&c);
}

/// Greška protokola skida i zahteve te veze koji čekaju. Upit roditelju ostaje, pa snaga iz njega
/// pokriva sledeće zahteve.
TEST(Obrada_GreskaUklanjaZahteveKojiCekaju)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 100));
    Zatrazi(&c, UREDJAJ_A, 1, 60000, 5000);
    PROVERI(Upitano(&c, 1, 60000, 4700));
    Zatrazi(&c, UREDJAJ_A, 1, 60000, 5000);
    Poruka p;
    PROVERI(Sledeca(&c, TipPoruke::PREKINI, UREDJAJ_A, &p));
    PROVERI(Prazan(&c));
    PROVERI(Stanje(&c, 0, 0, 60000, 0));

    Zatrazi(&c, UREDJAJ_B, 1, 40000, 5000);  // pokriven je upitom isključenog uređaja
    PROVERI(Prazan(&c));
    Registruj(&c, UREDJAJ_B, Uloga::UREDJAJ, 1002, 0);  // i ponovljen REGISTER je greška
    PROVERI(Sledeca(&c, TipPoruke::PREKINI, UREDJAJ_B, &p));
    PROVERI(Stanje(&c, 0, 0, 60000, 0));

    Odgovor(&c, 1, 60000);
    PROVERI(Prazan(&c));  // niko od isključenih ne dobija odobrenje
    PROVERI(Stanje(&c, 60000, 0, 0, 0));
    Oslobodi(&c);
}

/// Kada greška skine prvi zahtev iz liste, sledeći koji staje u H odmah dobija odobrenje, a višak
/// koji više niko ne čeka vraća se roditelju.
TEST(Obrada_GreskaOslobadjaListu)
{
    Ispitni c;
    Poruka p;
    PROVERI(PripremiPovezan(&c, 100000, 100));
    Zatrazi(&c, UREDJAJ_A, 1, 30000, 5000);
    Odgovor(&c, 1, 30000);
    Vrati(&c, UREDJAJ_A, 1, 0);
    Zatrazi(&c, UREDJAJ_A, 2, 60000, 5000);
    Zatrazi(&c, UREDJAJ_B, 1, 30000, 5000);
    IsprazniIzlaz(&c);
    PROVERI(Stanje(&c, 30000, 0, 60000, 90000));
    Zatrazi(&c, UREDJAJ_A, 2, 60000, 5000);
    PROVERI(Sledeca(&c, TipPoruke::PREKINI, UREDJAJ_A, &p));
    PROVERI(Odgovoreno(&c, UREDJAJ_B, 1, Razlog::OK, 30000));
    PROVERI(Prazan(&c));
    PROVERI(Stanje(&c, 30000, 30000, 60000, 0));
    Oslobodi(&c);

    PROVERI(PripremiPovezan(&c, 100000, 0));
    Zatrazi(&c, UREDJAJ_A, 1, 10000, 5000);
    Odgovor(&c, 1, 10000);
    Zatrazi(&c, UREDJAJ_A, 2, 60000, 5000);
    Vrati(&c, UREDJAJ_A, 1, 0);
    IsprazniIzlaz(&c);
    PROVERI(Stanje(&c, 10000, 0, 60000, 60000));
    Zatrazi(&c, UREDJAJ_A, 2, 60000, 5000);
    PROVERI(Sledeca(&c, TipPoruke::PREKINI, UREDJAJ_A, &p));
    PROVERI(Vraceno(&c, 10000));
    PROVERI(Stanje(&c, 0, 0, 60000, 0));
    Odgovor(&c, 2, 60000);
    PROVERI(Vraceno(&c, 60000));
    PROVERI(Stanje(&c, 0, 0, 0, 0));
    Oslobodi(&c);
}

/// Odgovor roditelja čija se polja ne slažu je greška: snaga se ne knjiži, a veza se prekida.
TEST(Obrada_NeskladanOdgovor)
{
    const struct {
        uint8_t odobreno;
        Razlog  razlog;
        SnagaW  snaga;
    } slucajevi[] = {{0, Razlog::BUDZET, 10000},
                     {0, Razlog::OK, 0},
                     {1, Razlog::BUDZET, 10000},
                     {1, Razlog::OK, 0}};
    for (const auto& s : slucajevi) {
        Ispitni c;
        PROVERI(PripremiPovezan(&c, 100000, 100));
        Zatrazi(&c, UREDJAJ_A, 1, 10000, 5000);
        PROVERI(Upitano(&c, 1, 10000, 4700));
        Poruka p = Poruka_Napravi(TipPoruke::POWER_RESP);
        p.telo.resp = {1, s.odobreno, s.razlog, s.snaga};
        Obradi(&c, &p, RODITELJ);
        PROVERI(Sledeca(&c, TipPoruke::PREKINI, RODITELJ, &p));
        PROVERI(Odgovoreno(&c, UREDJAJ_A, 1, Razlog::ODOZGO, 0));
        PROVERI_JEDNAKO(1, c.o.brojaci.gresaka_protokola);
        PROVERI(Stanje(&c, 0, 0, 0, 0));
        PROVERI(c.o.stanje_roditelja == StanjeRegistracije::NEPOVEZAN);
        Oslobodi(&c);
    }
}

/// Odgovor sa veze koja nije trenutna veza ka roditelju ne menja budžet.
TEST(Obrada_OdgovorStareVeze)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 100));
    Zatrazi(&c, UREDJAJ_A, 1, 10000, 5000);
    IsprazniIzlaz(&c);
    const IdVeze druge[] = {{RODITELJ.soket, 77}, UREDJAJ_B};
    for (const IdVeze& veza : druge) {
        Poruka p = Poruka_Napravi(TipPoruke::POWER_RESP);
        p.telo.resp.req_id = 1;
        p.telo.resp.odobreno = 1;
        p.telo.resp.snaga = 10000;
        Obradi(&c, &p, veza);
        PROVERI(Stanje(&c, 0, 0, 10000, 10000));
    }
    PROVERI(Prazan(&c));
    Oslobodi(&c);
}

/// RELEASE uređaja vraća iznos iz HM2 tačno jednom, bez obzira na iznos u poruci.
TEST(Obrada_ReleaseUredjaja)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 100));
    Zatrazi(&c, UREDJAJ_A, 1, 10000, 5000);
    Odgovor(&c, 1, 10000);
    PROVERI(Upitano(&c, 1, 10000, 4700));
    PROVERI(Odgovoreno(&c, UREDJAJ_A, 1, Razlog::OK, 10000));

    Vrati(&c, UREDJAJ_A, 2, 10000);
    Vrati(&c, UREDJAJ_B, 1, 10000);  // isti req_id, ali drugi uređaj
    PROVERI(Stanje(&c, 10000, 10000, 0, 0));
    Vrati(&c, UREDJAJ_A, 1, 999999);
    Vrati(&c, UREDJAJ_A, 1, 0);
    PROVERI(Stanje(&c, 10000, 0, 0, 0));
    PROVERI(Prazan(&c));
    Oslobodi(&c);
}

/// Zbirni povrat agregatora: delimičan, zatim preko preostalog iznosa, što je greška protokola.
TEST(Obrada_ReleaseAgregatora)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 100));
    Zatrazi(&c, DETE, 1, 10000, 5000);
    Odgovor(&c, 1, 10000);
    PROVERI(Upitano(&c, 1, 10000, 4700));
    PROVERI(Odgovoreno(&c, DETE, 1, Razlog::OK, 10000));
    Vrati(&c, DETE, 0, 4000);
    PROVERI(Stanje(&c, 10000, 6000, 0, 0));

    Vrati(&c, DETE, 0, 6001);
    Poruka p;
    PROVERI(Sledeca(&c, TipPoruke::PREKINI, DETE, &p));
    PROVERI(Stanje(&c, 10000, 6000, 0, 0));
    Vrati(&c, DETE, 0, 6000);  // veza se prekida, pa se i ispravna poruka odbacuje
    PROVERI(Stanje(&c, 10000, 6000, 0, 0));
    PROVERI(Prazan(&c));
    Oslobodi(&c);
}

/// Povrat od 0 W i povrat sa req_id nisu dozvoljeni agregatoru.
TEST(Obrada_ReleaseAgregatoraNeispravan)
{
    for (uint32_t req_id = 0; req_id < 2; ++req_id) {
        Ispitni c;
        PROVERI(PripremiPovezan(&c, 100000, 100));
        Zatrazi(&c, DETE, 1, 10000, 5000);
        Odgovor(&c, 1, 10000);
        PROVERI(Upitano(&c, 1, 10000, 4700));
        PROVERI(Odgovoreno(&c, DETE, 1, Razlog::OK, 10000));
        Vrati(&c, DETE, req_id, req_id * 5000);
        Poruka p;
        PROVERI(Sledeca(&c, TipPoruke::PREKINI, DETE, &p));
        PROVERI(Stanje(&c, 10000, 10000, 0, 0));
        Oslobodi(&c);
    }
}

/// Višak se vraća tek kada je veći od praga (30% od 100 kW), i to ceo.
TEST(Obrada_PragViska)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 30));
    Zatrazi(&c, UREDJAJ_A, 1, 30000, 5000);
    Zatrazi(&c, UREDJAJ_A, 2, 1, 5000);
    Zatrazi(&c, UREDJAJ_A, 3, 50000, 5000);
    Odgovor(&c, 1, 30000);
    Odgovor(&c, 2, 1);
    Odgovor(&c, 3, 50000);
    IsprazniIzlaz(&c);
    Vrati(&c, UREDJAJ_A, 1, 0);
    PROVERI(Prazan(&c));
    PROVERI(Stanje(&c, 80001, 50001, 0, 0));
    Vrati(&c, UREDJAJ_A, 2, 0);
    PROVERI(Vraceno(&c, 30001));
    PROVERI(Stanje(&c, 50000, 50000, 0, 0));
    Oslobodi(&c);
}

/// Dok neko čeka, višak se ne vraća, iako je prag 0.
TEST(Obrada_VisakDokNekoCeka)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 0));
    Zatrazi(&c, UREDJAJ_A, 1, 10000, 5000);
    Odgovor(&c, 1, 10000);
    Zatrazi(&c, UREDJAJ_B, 1, 40000, 5000);
    IsprazniIzlaz(&c);
    Vrati(&c, UREDJAJ_A, 1, 0);
    PROVERI(Prazan(&c));
    PROVERI(Stanje(&c, 10000, 0, 40000, 40000));
    Oslobodi(&c);
}

/// Vraćena snaga odobrava zahtev koji čeka, a tek zatim se vraća višak.
TEST(Obrada_ReleaseOdobravaCekanje)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 0));
    Zatrazi(&c, UREDJAJ_A, 1, 60000, 5000);
    Odgovor(&c, 1, 60000);
    Zatrazi(&c, UREDJAJ_B, 1, 40000, 5000);
    PROVERI(Upitano(&c, 1, 60000, 4700));
    PROVERI(Odgovoreno(&c, UREDJAJ_A, 1, Razlog::OK, 60000));
    PROVERI(Upitano(&c, 2, 40000, 4700));

    Vrati(&c, UREDJAJ_A, 1, 0);
    PROVERI(Odgovoreno(&c, UREDJAJ_B, 1, Razlog::OK, 40000));
    PROVERI(Vraceno(&c, 20000));
    PROVERI(Stanje(&c, 40000, 40000, 40000, 0));
    Odgovor(&c, 2, 40000);
    PROVERI(Vraceno(&c, 40000));
    PROVERI(Stanje(&c, 40000, 40000, 0, 0));
    Oslobodi(&c);
}

// ---------------------------------------------------------------------------------------------
// STATUS, invarijante i trag
// ---------------------------------------------------------------------------------------------

/// STATUS ide na svakih 10 TICK-ova i samo preko potvrđene veze.
TEST(Obrada_SopstveniStatus)
{
    const IdVeze bez_veze = {INVALID_SOCKET, 0};
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 100));
    Zatrazi(&c, UREDJAJ_A, 1, 10000, 5000);
    Odgovor(&c, 1, 10000);
    Zatrazi(&c, UREDJAJ_B, 1, 5000, 5000);
    IsprazniIzlaz(&c);
    Poruka p;
    for (int krug = 0; krug < 2; ++krug) {
        for (int i = 0; i < 9; ++i) {
            Dogadjaj(&c, TipPoruke::TICK, bez_veze);
        }
        PROVERI(Prazan(&c));
        Dogadjaj(&c, TipPoruke::TICK, bez_veze);
        PROVERI(Sledeca(&c, TipPoruke::STATUS, RODITELJ, &p));
        PROVERI(Prazan(&c));
    }
    const TeloStatus s = p.telo.status;
    PROVERI(s.id == ID_CVORA && s.parent_id == 3 && s.B == 100000);
    PROVERI(s.H == 10000 && s.U == 10000 && s.R == 5000 && s.W == 5000);
    PROVERI(s.br_uredjaja == 2 && s.br_dece == 1);
    Oslobodi(&c);

    PROVERI(Pripremi(&c, 100000, 100));
    for (int i = 0; i < 30; ++i) {
        Dogadjaj(&c, TipPoruke::TICK, bez_veze);
    }
    PROVERI(Prazan(&c));
    Oslobodi(&c);
}

/// STATUS iz podstabla ide naviše sa izvornim id i parent_id. Uređaj ne sme da ga pošalje.
TEST(Obrada_ProsledjenStatus)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 100));
    Poruka p = Poruka_Napravi(TipPoruke::STATUS);
    p.telo.status.id = 15;
    p.telo.status.parent_id = 9;
    p.telo.status.U = 123;
    Obradi(&c, &p, DETE);
    Poruka izlaz;
    PROVERI(Sledeca(&c, TipPoruke::STATUS, RODITELJ, &izlaz));
    PROVERI(memcmp(&p.telo.status, &izlaz.telo.status, sizeof(TeloStatus)) == 0);

    Obradi(&c, &p, UREDJAJ_A);
    PROVERI(Sledeca(&c, TipPoruke::PREKINI, UREDJAJ_A, &izlaz));
    PROVERI(Prazan(&c));
    Oslobodi(&c);
}

/// Provera invarijanti vidi svako odstupanje, pa brojač prekršaja u testovima ima smisla.
TEST(Obrada_ProveraInvarijanti)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 100));
    Zatrazi(&c, UREDJAJ_A, 1, 10000, 5000);
    Odgovor(&c, 1, 10000);
    Zatrazi(&c, DETE, 1, 5000, 5000);
    Odgovor(&c, 2, 5000);
    Zatrazi(&c, UREDJAJ_B, 1, 5000, 5000);
    PROVERI(Stanje(&c, 15000, 15000, 5000, 5000));
    PROVERI(Obrada_ProveriInvarijante(&c.o));

    uint64_t* polja[] = {&c.o.H, &c.o.U, &c.o.R, &c.o.W};
    for (uint64_t* polje : polja) {
        *polje -= 1;
        PROVERI(!Obrada_ProveriInvarijante(&c.o));
        *polje += 1;
    }
    c.o.H += 80001;  // samo H + R > B
    PROVERI(!Obrada_ProveriInvarijante(&c.o));
    c.o.H -= 80001;

    Klijent* k = static_cast<Klijent*>(HashMap_Nadji(&c.o.klijenti, UREDJAJ_A.soket));
    Klijent* d = static_cast<Klijent*>(HashMap_Nadji(&c.o.klijenti, DETE.soket));
    PROVERI(k != nullptr && d != nullptr);
    k->odobreno -= 1;
    PROVERI(!Obrada_ProveriInvarijante(&c.o));
    d->odobreno += 1;  // zbir HM1 je tačan, ali se HM1 i HM2 ne slažu
    PROVERI(!Obrada_ProveriInvarijante(&c.o));
    k->odobreno += 1;
    d->odobreno -= 1;
    PROVERI(Karantin_Dodaj(&c.o.karantin, 1, T0));
    PROVERI(!Obrada_ProveriInvarijante(&c.o));
    Karantin_Isprazni(&c.o.karantin);
    PROVERI(Obrada_ProveriInvarijante(&c.o));
    Oslobodi(&c);
}

/// Trag: jedan red po zahtevu sa odlukom, razlogom i upitom koji je zbog njega poslat.
TEST(Obrada_TragUCsv)
{
    Ispitni c;
    PROVERI(PripremiPovezan(&c, 100000, 100));
    Zatrazi(&c, UREDJAJ_A, 1, 10000, 5000);
    c.sada = T0 + 20;
    Odgovor(&c, 1, 10000);
    Vrati(&c, UREDJAJ_A, 1, 0);
    Zatrazi(&c, DETE, 5, 8000, 5000);
    Zatrazi(&c, UREDJAJ_B, 1, 100001, 5000);

    char folder[MAX_PATH];
    char putanja[MAX_PATH];
    PROVERI(GetTempPathA(MAX_PATH, folder) > 0);
    PROVERI(GetTempFileNameA(folder, "ikp", 0, putanja) != 0);
    PROVERI(Trag_Sacuvaj(&c.o.trag, ID_CVORA, putanja));
    char tekst[512] = {};
    FILE* f = nullptr;
    PROVERI(fopen_s(&f, putanja, "r") == 0);
    const size_t procitano = fread(tekst, 1, sizeof(tekst) - 1, f);
    fclose(f);
    DeleteFileA(putanja);
    PROVERI(procitano > 0);
    PROVERI(strcmp("vreme_ms,cvor,posiljalac,req_id,snaga_w,odluka,razlog,up_req_id,cekao\n"
                   "1000020,7,1001,1,10000,odobreno,OK,1,1\n"
                   "1000020,7,9,5,8000,odobreno,OK,0,0\n"
                   "1000020,7,1002,1,100001,odbijeno,BUDZET,0,0\n",
                   tekst) == 0);
    Oslobodi(&c);
}

/// Pun trag samo broji nove zapise, a isključen ne radi ništa.
TEST(Trag_PunIIskljucen)
{
    const ZapisTraga z = {T0, 1001, 1, 500, Razlog::OK, false, 0};
    Trag t;
    PROVERI(Trag_Inicijalizuj(&t, 2));
    for (int i = 0; i < 5; ++i) {
        Trag_Dodaj(&t, &z);
    }
    PROVERI_JEDNAKO(2, t.broj);
    PROVERI_JEDNAKO(3, t.odbaceno);
    PROVERI(!Trag_Sacuvaj(&t, 1, "nepostojeci_folder/trag.csv"));
    Trag_Oslobodi(&t);
    Trag_Oslobodi(&t);

    PROVERI(Trag_Inicijalizuj(&t, 0));
    Trag_Dodaj(&t, &z);
    PROVERI_JEDNAKO(0, t.broj);
    PROVERI_JEDNAKO(0, t.odbaceno);
    Trag_Oslobodi(&t);
}

// ---------------------------------------------------------------------------------------------
// Celo stablo bez mreže
// ---------------------------------------------------------------------------------------------

static const uint32_t BR_CVOROVA = 4;
static const uint32_t BR_UREDJAJA = 100;
static const uint32_t PO_UREDJAJU = 100;

/// Simulirano stablo: koren 1, regioni 2 i 3, podregion 4 ispod regiona 3. Umesto Izvora test
/// sam odobrava korenu iz `ukupno`. Uređaji su na regionu 2 i podregionu.
struct Simulacija {
    Obrada   cvor[BR_CVOROVA + 1];  ///< indeks je ID; 0 se ne koristi
    Red      ulaz[BR_CVOROVA + 1];
    Red      izlaz[BR_CVOROVA + 1];
    uint64_t sada;
    uint64_t izdato;  ///< korenu od Izvora
    uint64_t ukupno;
    uint32_t slucajan;
    uint32_t poslednji_rok[BR_CVOROVA + 1];  ///< rok_ms poslednjeg upita koji je čvor poslao
    SnagaW   drzi[BR_UREDJAJA];
    uint32_t zahteva[BR_UREDJAJA];
    uint32_t odgovora[BR_UREDJAJA];
    uint32_t odobrenja;
    uint32_t odbijanja;
    bool     greska;
};

static const uint32_t RODITELJ_CVORA[BR_CVOROVA + 1] = {0, 0, 1, 1, 3};

/// Veza ka čvoru ili uređaju sa datim ID-jem. Broj 0 znači „nema veze“, pa je pomeren za 1.
static IdVeze VezaKa(uint32_t id)
{
    return {id + 1, id + 1};
}

static uint32_t Slucajan(Simulacija* s)
{
    s->slucajan ^= s->slucajan << 13;
    s->slucajan ^= s->slucajan >> 17;
    s->slucajan ^= s->slucajan << 5;
    return s->slucajan;
}

static uint32_t CvorUredjaja(uint32_t i)
{
    return i % 2 == 0 ? 2 : 4;
}

static void Stigla(Simulacija* s, uint32_t cvor, Poruka p, const IdVeze& veza)
{
    p.veza = veza;
    p.vreme_prijema_ms = s->sada;
    if (!Red_Stavi(&s->ulaz[cvor], &p)) {
        s->greska = true;
    }
}

/// Izvor: odobrava korenu dok ima snage.
static void Izvor(Simulacija* s, const Poruka& p)
{
    if (p.tip == TipPoruke::RELEASE) {
        s->greska = s->greska || p.telo.rel.snaga > s->izdato;
        s->izdato -= p.telo.rel.snaga;
    } else if (p.tip == TipPoruke::POWER_REQ) {
        const bool ima = s->izdato + p.telo.req.snaga <= s->ukupno;
        Poruka r = Poruka_Napravi(TipPoruke::POWER_RESP);
        r.telo.resp.req_id = p.telo.req.req_id;
        r.telo.resp.odobreno = ima ? 1 : 0;
        r.telo.resp.razlog = ima ? Razlog::OK : Razlog::BUDZET;
        r.telo.resp.snaga = ima ? p.telo.req.snaga : 0;
        s->izdato += r.telo.resp.snaga;
        Stigla(s, 1, r, VezaKa(0));
    }
}

/// Obrađuje jednu poruku čvora i prenosi sve što je on poslao. Vraća false ako nema poruke.
static bool Korak(Simulacija* s, uint32_t cvor)
{
    Poruka p;
    if (Red_Uzmi(&s->ulaz[cvor], &p, 0) != IshodReda::Preuzeto) {
        return false;
    }
    Obrada_Obradi(&s->cvor[cvor], &p, s->sada, &s->izlaz[cvor]);
    s->greska = s->greska || !Obrada_ProveriInvarijante(&s->cvor[cvor]);
    while (Red_Uzmi(&s->izlaz[cvor], &p, 0) == IshodReda::Preuzeto) {
        const uint32_t ka = p.veza.broj - 1;
        if (p.tip == TipPoruke::POWER_REQ) {
            s->poslednji_rok[cvor] = p.telo.req.rok_ms;
        }
        if (ka == 0) {
            Izvor(s, p);
        } else if (ka <= BR_CVOROVA) {
            Stigla(s, ka, p, VezaKa(cvor));
        } else if (p.tip == TipPoruke::POWER_RESP) {
            const uint32_t i = ka - 1000;
            ++s->odgovora[i];
            s->greska = s->greska || p.telo.resp.req_id != s->zahteva[i];
            s->drzi[i] = p.telo.resp.snaga;
            ++(p.telo.resp.odobreno != 0 ? s->odobrenja : s->odbijanja);
        }
    }
    return true;
}

/// Obrađuje sve poruke u svim čvorovima dok se stablo ne smiri.
static void Smiri(Simulacija* s)
{
    bool radi = true;
    while (radi) {
        radi = false;
        for (uint32_t c = 1; c <= BR_CVOROVA; ++c) {
            while (Korak(s, c)) {
                radi = true;
            }
        }
    }
}

static void PosaljiUredjaj(Simulacija* s, uint32_t i, SnagaW snaga)
{
    Poruka p = Poruka_Napravi(TipPoruke::POWER_REQ);
    p.telo.req.req_id = ++s->zahteva[i];
    p.telo.req.snaga = snaga;
    p.telo.req.rok_ms = Konst::ROK_UREDJAJA_MS;
    Stigla(s, CvorUredjaja(i), p, VezaKa(1000 + i));
}

static void OtpustiUredjaj(Simulacija* s, uint32_t i)
{
    Poruka p = Poruka_Napravi(TipPoruke::RELEASE);
    p.telo.rel.req_id = s->zahteva[i];
    s->drzi[i] = 0;
    Stigla(s, CvorUredjaja(i), p, VezaKa(1000 + i));
}

static bool PripremiStablo(Simulacija* s, uint32_t prag)
{
    const SnagaW budzet[BR_CVOROVA + 1] = {0, 300000, 200000, 150000, 100000};
    s->sada = T0;
    s->ukupno = 250000;
    s->slucajan = 2463534242U;
    for (uint32_t c = 1; c <= BR_CVOROVA; ++c) {
        const ObradaPodesavanja pod = {c, budzet[c], prag, 0};
        if (!Obrada_Inicijalizuj(&s->cvor[c], &pod) || !Red_Inicijalizuj(&s->ulaz[c], 64, 65536) ||
            !Red_Inicijalizuj(&s->izlaz[c], 64, 65536)) {
            return false;
        }
    }
    for (uint32_t c = 1; c <= BR_CVOROVA; ++c) {
        const uint32_t roditelj = RODITELJ_CVORA[c];
        Stigla(s, c, Poruka_Napravi(TipPoruke::PARENT_UP), VezaKa(roditelj));
        if (roditelj == 0) {
            Stigla(s, c, Poruka_Napravi(TipPoruke::REGISTER_ACK), VezaKa(0));
            continue;
        }
        Poruka p = Poruka_Napravi(TipPoruke::REGISTER);
        p.telo.reg.tip_klijenta = Uloga::AGREGATOR;
        p.telo.reg.id = c;
        p.telo.reg.budzet = budzet[c];
        Stigla(s, roditelj, p, VezaKa(c));
    }
    for (uint32_t i = 0; i < BR_UREDJAJA; ++i) {
        Poruka p = Poruka_Napravi(TipPoruke::REGISTER);
        p.telo.reg.tip_klijenta = Uloga::UREDJAJ;
        p.telo.reg.id = 1000 + i;
        Stigla(s, CvorUredjaja(i), p, VezaKa(1000 + i));
    }
    Smiri(s);
    return !s->greska;
}

static void OslobodiStablo(Simulacija* s)
{
    for (uint32_t c = 1; c <= BR_CVOROVA; ++c) {
        Obrada_Oslobodi(&s->cvor[c]);
        Red_Oslobodi(&s->ulaz[c]);
        Red_Oslobodi(&s->izlaz[c]);
    }
}

static bool BezPrekrsaja(const Simulacija* s)
{
    for (uint32_t c = 1; c <= BR_CVOROVA; ++c) {
        if (s->cvor[c].brojaci.prekrsaja != 0 || s->cvor[c].brojaci.gresaka_protokola != 0) {
            return false;
        }
    }
    return !s->greska;
}

/// Zahtev sa podregiona prolazi sva tri nivoa do Izvora: 5000 → 4700 → 4400 → 4100 ms.
TEST(ObradaStablo_RokPoDubini)
{
    static Simulacija s;
    s = {};
    PROVERI(PripremiStablo(&s, 0));
    PosaljiUredjaj(&s, 1, 10000);
    Smiri(&s);
    PROVERI_JEDNAKO(10000, s.drzi[1]);
    PROVERI_JEDNAKO(4700, s.poslednji_rok[4]);
    PROVERI_JEDNAKO(4400, s.poslednji_rok[3]);
    PROVERI_JEDNAKO(4100, s.poslednji_rok[1]);
    PROVERI_JEDNAKO(10000, s.izdato);

    OtpustiUredjaj(&s, 1);
    Smiri(&s);
    PROVERI_JEDNAKO(0, s.izdato);
    PROVERI(BezPrekrsaja(&s));
    OslobodiStablo(&s);
}

/// 10.000 zahteva sa 100 uređaja uz slučajan redosled poruka. Svaki zahtev ima tačno jedan
/// odgovor i budžet se nijednom ne prelazi. Na kraju je R = W = 0, a U svakog čvora jednako je
/// rezervi koju drže njegovi podređeni agregatori. Sa pragom 0 rezerve nema, pa je svuda U = 0.
static bool DesetHiljada(uint32_t prag)
{
    static Simulacija s;
    s = {};
    if (!PripremiStablo(&s, prag)) {
        return false;
    }
    uint32_t zavrsenih = 0;
    bool ispravno = true;
    // Ograničen broj koraka: izgubljen odgovor treba da obori test, a ne da ga zaglavi.
    for (uint32_t korak = 0; zavrsenih < BR_UREDJAJA && korak < 1000000 && ispravno; ++korak) {
        const uint32_t i = Slucajan(&s) % BR_UREDJAJA;
        if (s.odgovora[i] == s.zahteva[i]) {
            if (s.drzi[i] > 0) {
                OtpustiUredjaj(&s, i);
            }
            if (s.zahteva[i] < PO_UREDJAJU) {
                PosaljiUredjaj(&s, i, 1000 + Slucajan(&s) % 9000);
            }
        }
        for (uint32_t k = Slucajan(&s) % 8; k > 0; --k) {
            Korak(&s, 1 + Slucajan(&s) % BR_CVOROVA);
        }
        // Zbir koji uređaji stvarno drže: ukupno i na podregionu.
        uint64_t ukupno = 0;
        uint64_t podregion = 0;
        zavrsenih = 0;
        for (uint32_t u = 0; u < BR_UREDJAJA; ++u) {
            ukupno += s.drzi[u];
            podregion += CvorUredjaja(u) == 4 ? s.drzi[u] : 0;
            zavrsenih += s.odgovora[u] == PO_UREDJAJU && s.drzi[u] == 0 ? 1 : 0;
        }
        ispravno = ukupno <= s.ukupno && podregion <= 100000 && s.izdato <= s.ukupno && !s.greska;
    }
    Smiri(&s);

    for (uint32_t c = 1; c <= BR_CVOROVA; ++c) {
        uint64_t rezerva_dece = 0;
        for (uint32_t d = 2; d <= BR_CVOROVA; ++d) {
            rezerva_dece += RODITELJ_CVORA[d] == c ? s.cvor[d].H : 0;
        }
        ispravno = ispravno && s.cvor[c].U == rezerva_dece && s.cvor[c].R == 0 &&
                   s.cvor[c].W == 0 && HashMap_Broj(&s.cvor[c].odobrenja) == 0 &&
                   (prag > 0 || s.cvor[c].U == 0);
    }
    ispravno = ispravno && BezPrekrsaja(&s) && s.izdato == s.cvor[1].H &&
               s.odobrenja + s.odbijanja == BR_UREDJAJA * PO_UREDJAJU && s.odobrenja > 0 &&
               s.odbijanja > 0 && (prag > 0 || s.izdato == 0);
    OslobodiStablo(&s);
    return ispravno;
}

TEST(ObradaStablo_DesetHiljadaBezRezerve)
{
    PROVERI(DesetHiljada(0));
}

TEST(ObradaStablo_DesetHiljadaSaRezervom)
{
    PROVERI(DesetHiljada(30));
}
