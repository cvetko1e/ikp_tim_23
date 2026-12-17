/**
 * @file test_protokol.cpp
 * Testovi mrežnog formata poruka (K5) i pomoćnih funkcija iz tipovi.h.
 */

#include "protokol.h"
#include "test_okvir.h"

#include <string.h>

namespace {

/// Serijalizuje poruku i upisuje je u bafer. Vraća broj upisanih bajtova ili -1.
int Posalji(KruzniBafer* kb, const Poruka* p)
{
    uint8_t buf[MAX_PORUKA_B];
    const int n = Protokol_Serijalizuj(p, buf, MAX_PORUKA_B);
    if (n < 0 || KruzniBafer_Upisi(kb, buf, static_cast<uint32_t>(n)) != static_cast<uint32_t>(n)) {
        return -1;
    }
    return n;
}

/// Upisuje sirove bajtove (npr. ručno napravljeno zaglavlje) u bafer.
void UpisiBajtove(KruzniBafer* kb, const uint8_t* b, uint32_t n)
{
    KruzniBafer_Upisi(kb, b, n);
}

Poruka PrimerZaTip(TipPoruke tip)
{
    Poruka p = Poruka_Napravi(tip);
    switch (tip) {
    case TipPoruke::REGISTER:
        p.telo.reg.tip_klijenta = Uloga::AGREGATOR;
        p.telo.reg.id = 4;
        p.telo.reg.budzet = 1500000;
        break;
    case TipPoruke::REGISTER_ACK:
        p.telo.ack.status = StatusRegistracije::DUPLI_ID;
        p.telo.ack.parent_id = 3;
        break;
    case TipPoruke::POWER_REQ:
        p.telo.req.req_id = 0x01020304u;
        p.telo.req.snaga = 50000;
        p.telo.req.rok_ms = 4700;
        break;
    case TipPoruke::POWER_RESP:
        p.telo.resp.req_id = 101;
        p.telo.resp.odobreno = 0;
        p.telo.resp.razlog = Razlog::BEZ_RODITELJA;
        p.telo.resp.snaga = 0;
        break;
    case TipPoruke::RELEASE:
        p.telo.rel.req_id = 0;
        p.telo.rel.snaga = 12345;
        break;
    case TipPoruke::STATUS:
        p.telo.status.id = 4;
        p.telo.status.parent_id = 3;
        p.telo.status.B = 1500000;
        p.telo.status.H = 600000;
        p.telo.status.U = 550000;
        p.telo.status.R = 40000;
        p.telo.status.W = 90000;
        p.telo.status.br_uredjaja = 2;
        p.telo.status.br_dece = 1;
        break;
    case TipPoruke::REVOKE:
        p.telo.revoke.razlog = Razlog::GASENJE;
        break;
    default:
        break;
    }
    return p;
}

/// Da li su tip i telo dve poruke isti (poredi samo polja tela za taj tip).
bool IstaTela(const Poruka& a, const Poruka& b)
{
    if (a.tip != b.tip) return false;
    switch (a.tip) {
    case TipPoruke::REGISTER:
        return a.telo.reg.tip_klijenta == b.telo.reg.tip_klijenta && a.telo.reg.id == b.telo.reg.id &&
               a.telo.reg.budzet == b.telo.reg.budzet;
    case TipPoruke::REGISTER_ACK:
        return a.telo.ack.status == b.telo.ack.status && a.telo.ack.parent_id == b.telo.ack.parent_id;
    case TipPoruke::POWER_REQ:
        return a.telo.req.req_id == b.telo.req.req_id && a.telo.req.snaga == b.telo.req.snaga &&
               a.telo.req.rok_ms == b.telo.req.rok_ms;
    case TipPoruke::POWER_RESP:
        return a.telo.resp.req_id == b.telo.resp.req_id && a.telo.resp.odobreno == b.telo.resp.odobreno &&
               a.telo.resp.razlog == b.telo.resp.razlog && a.telo.resp.snaga == b.telo.resp.snaga;
    case TipPoruke::RELEASE:
        return a.telo.rel.req_id == b.telo.rel.req_id && a.telo.rel.snaga == b.telo.rel.snaga;
    case TipPoruke::STATUS:
        return a.telo.status.id == b.telo.status.id && a.telo.status.parent_id == b.telo.status.parent_id &&
               a.telo.status.B == b.telo.status.B && a.telo.status.H == b.telo.status.H &&
               a.telo.status.U == b.telo.status.U && a.telo.status.R == b.telo.status.R &&
               a.telo.status.W == b.telo.status.W && a.telo.status.br_uredjaja == b.telo.status.br_uredjaja &&
               a.telo.status.br_dece == b.telo.status.br_dece;
    case TipPoruke::REVOKE:
        return a.telo.revoke.razlog == b.telo.revoke.razlog;
    default:
        return false;
    }
}

const TipPoruke kMrezniTipovi[] = {
    TipPoruke::REGISTER, TipPoruke::REGISTER_ACK, TipPoruke::POWER_REQ, TipPoruke::POWER_RESP,
    TipPoruke::RELEASE,  TipPoruke::STATUS,       TipPoruke::REVOKE,
};

const TipPoruke kInterniTipovi[] = {
    TipPoruke::TICK, TipPoruke::DISCONNECT, TipPoruke::PARENT_DOWN,
    TipPoruke::PARENT_UP, TipPoruke::SHUTDOWN, TipPoruke::ZATVORI, TipPoruke::PREKINI,
};

}  // namespace

TEST(Tipovi_MrezneIInternePoruke)
{
    for (TipPoruke t : kMrezniTipovi) {
        PROVERI(Poruka_JeMrezna(t));
        PROVERI(strcmp(Poruka_ImeTipa(t), "?") != 0);
    }
    for (TipPoruke t : kInterniTipovi) {
        PROVERI(!Poruka_JeMrezna(t));
    }
    PROVERI(!Poruka_JeMrezna(TipPoruke::NEPOZNATA));
    PROVERI(strcmp(Poruka_ImeTipa(TipPoruke::POWER_REQ), "POWER_REQ") == 0);
    PROVERI(strcmp(Razlog_Ime(Razlog::BEZ_RODITELJA), "BEZ_RODITELJA") == 0);

    const Poruka p = Poruka_Napravi(TipPoruke::TICK);
    PROVERI(p.tip == TipPoruke::TICK);
    PROVERI(p.veza.soket == INVALID_SOCKET);
    PROVERI_JEDNAKO(0, p.veza.broj);
}

TEST(Protokol_DuzineTela)
{
    PROVERI_JEDNAKO(9, Protokol_DuzinaTela(TipPoruke::REGISTER));
    PROVERI_JEDNAKO(5, Protokol_DuzinaTela(TipPoruke::REGISTER_ACK));
    PROVERI_JEDNAKO(12, Protokol_DuzinaTela(TipPoruke::POWER_REQ));
    PROVERI_JEDNAKO(10, Protokol_DuzinaTela(TipPoruke::POWER_RESP));
    PROVERI_JEDNAKO(8, Protokol_DuzinaTela(TipPoruke::RELEASE));
    PROVERI_JEDNAKO(32, Protokol_DuzinaTela(TipPoruke::STATUS));
    PROVERI_JEDNAKO(1, Protokol_DuzinaTela(TipPoruke::REVOKE));
    PROVERI_JEDNAKO(-1, Protokol_DuzinaTela(TipPoruke::NEPOZNATA));
    for (TipPoruke t : kInterniTipovi) {
        PROVERI_JEDNAKO(-1, Protokol_DuzinaTela(t));
    }
    // Konstanta se proverava pri prevođenju; PROVERI_JEDNAKO nad dve konstante bi pod
    // MSVC /W4 dao C4127 (uslov je konstantan), a /WX to pretvara u grešku.
    static_assert(MAX_PORUKA_B == 36, "najduza poruka je STATUS: 4 + 32 B");
}

TEST(Protokol_PrimerBajtovaIzDizajna)
{
    // DIZAJN.md, Format poruka: POWER_REQ sa req_id = 7, 50 kW i rokom 5000 ms.
    Poruka p = Poruka_Napravi(TipPoruke::POWER_REQ);
    p.telo.req.req_id = 7;
    p.telo.req.snaga = 50000;
    p.telo.req.rok_ms = 5000;

    const uint8_t ocekivano[16] = {0x00, 0x03, 0x00, 0x0C, 0x00, 0x00, 0x00, 0x07,
                                   0x00, 0x00, 0xC3, 0x50, 0x00, 0x00, 0x13, 0x88};
    uint8_t buf[MAX_PORUKA_B];
    PROVERI_JEDNAKO(16, Protokol_Serijalizuj(&p, buf, MAX_PORUKA_B));
    PROVERI(memcmp(buf, ocekivano, sizeof(ocekivano)) == 0);
}

TEST(Protokol_SvakiTipTamoINazad)
{
    KruzniBafer kb;
    PROVERI(KruzniBafer_Inicijalizuj(&kb, 256));
    for (TipPoruke t : kMrezniTipovi) {
        Poruka poslato = PrimerZaTip(t);
        const int n = Posalji(&kb, &poslato);
        PROVERI_JEDNAKO(ZAGLAVLJE_B + Protokol_DuzinaTela(t), n);

        Poruka primljeno = Poruka_Napravi(TipPoruke::NEPOZNATA);
        PROVERI_JEDNAKO(1, Protokol_Izvuci(&kb, &primljeno));
        PROVERI(IstaTela(poslato, primljeno));
        PROVERI_JEDNAKO(0, KruzniBafer_Popunjeno(&kb));
    }
    KruzniBafer_Oslobodi(&kb);
}

TEST(Protokol_GranicneVrednosti)
{
    KruzniBafer kb;
    PROVERI(KruzniBafer_Inicijalizuj(&kb, 64));
    Poruka p = Poruka_Napravi(TipPoruke::STATUS);
    p.telo.status.id = 0xFFFFFFFFu;
    p.telo.status.parent_id = 0;
    p.telo.status.B = 0xFFFFFFFFu;
    p.telo.status.H = 0x80000000u;
    p.telo.status.U = 1;
    p.telo.status.R = 0xFFFFFFFEu;
    p.telo.status.W = 0x7FFFFFFFu;
    p.telo.status.br_uredjaja = 0xFFFF;
    p.telo.status.br_dece = 0x8000;
    PROVERI_JEDNAKO(36, Posalji(&kb, &p));
    Poruka q;
    PROVERI_JEDNAKO(1, Protokol_Izvuci(&kb, &q));
    PROVERI(IstaTela(p, q));
    KruzniBafer_Oslobodi(&kb);
}

TEST(Protokol_LokalnaPoljaSeNePrenose)
{
    KruzniBafer kb;
    PROVERI(KruzniBafer_Inicijalizuj(&kb, 64));
    // Ista poruka sa i bez lokalnih polja mora dati iste bajtove na mreži.
    const Poruka bez_lokalnih = PrimerZaTip(TipPoruke::POWER_REQ);
    Poruka p = bez_lokalnih;
    p.veza.soket = 1234;
    p.veza.broj = 77;
    p.vreme_prijema_ms = 999;
    p.trag = 5;
    uint8_t ocekivano[MAX_PORUKA_B];
    uint8_t dobijeno[MAX_PORUKA_B];
    const int n_ocekivano = Protokol_Serijalizuj(&bez_lokalnih, ocekivano, MAX_PORUKA_B);
    const int n_dobijeno = Protokol_Serijalizuj(&p, dobijeno, MAX_PORUKA_B);
    PROVERI_JEDNAKO(16, n_ocekivano);
    PROVERI_JEDNAKO(n_ocekivano, n_dobijeno);
    PROVERI(memcmp(ocekivano, dobijeno, static_cast<size_t>(n_ocekivano)) == 0);

    PROVERI(Posalji(&kb, &p) > 0);
    Poruka q;
    PROVERI_JEDNAKO(1, Protokol_Izvuci(&kb, &q));
    PROVERI(q.veza.soket == INVALID_SOCKET);
    PROVERI_JEDNAKO(0, q.veza.broj);
    PROVERI_JEDNAKO(0, q.vreme_prijema_ms);
    PROVERI_JEDNAKO(0, q.trag);
    KruzniBafer_Oslobodi(&kb);
}

TEST(Protokol_PorukaUDelovima)
{
    KruzniBafer kb;
    PROVERI(KruzniBafer_Inicijalizuj(&kb, 64));
    Poruka p = PrimerZaTip(TipPoruke::STATUS);
    uint8_t buf[MAX_PORUKA_B];
    const int n = Protokol_Serijalizuj(&p, buf, MAX_PORUKA_B);
    PROVERI_JEDNAKO(36, n);

    Poruka q;
    for (int i = 0; i < n - 1; ++i) {
        UpisiBajtove(&kb, buf + i, 1);
        PROVERI_JEDNAKO(0, Protokol_Izvuci(&kb, &q));
        PROVERI_JEDNAKO(i + 1, KruzniBafer_Popunjeno(&kb));  // nepotpuna poruka ostaje u baferu
    }
    UpisiBajtove(&kb, buf + n - 1, 1);
    PROVERI_JEDNAKO(1, Protokol_Izvuci(&kb, &q));
    PROVERI(IstaTela(p, q));
    PROVERI_JEDNAKO(0, KruzniBafer_Popunjeno(&kb));
    KruzniBafer_Oslobodi(&kb);
}

TEST(Protokol_ViseporukaUJednomPrijemu)
{
    // Simulira jedan recv() koji donese dve cele poruke i početak treće.
    KruzniBafer kb;
    PROVERI(KruzniBafer_Inicijalizuj(&kb, 128));
    const Poruka prva = PrimerZaTip(TipPoruke::POWER_REQ);
    const Poruka druga = PrimerZaTip(TipPoruke::RELEASE);
    const Poruka treca = PrimerZaTip(TipPoruke::REGISTER);

    uint8_t tok[3 * MAX_PORUKA_B];
    // Svaka dužina se proverava pre upotrebe, da regresija ne bi pisala van niza.
    const int kap = static_cast<int>(sizeof(tok));
    const int n1 = Protokol_Serijalizuj(&prva, tok, kap);
    PROVERI_JEDNAKO(16, n1);
    const int n2 = Protokol_Serijalizuj(&druga, tok + n1, kap - n1);
    PROVERI_JEDNAKO(12, n2);
    const int pocetak_trece = n1 + n2;
    const int n3 = Protokol_Serijalizuj(&treca, tok + pocetak_trece, kap - pocetak_trece);
    PROVERI_JEDNAKO(13, n3);
    const int duzina = pocetak_trece + n3;
    UpisiBajtove(&kb, tok, static_cast<uint32_t>(pocetak_trece + 5));

    Poruka q;
    PROVERI_JEDNAKO(1, Protokol_Izvuci(&kb, &q));
    PROVERI(IstaTela(prva, q));
    PROVERI_JEDNAKO(1, Protokol_Izvuci(&kb, &q));
    PROVERI(IstaTela(druga, q));
    PROVERI_JEDNAKO(0, Protokol_Izvuci(&kb, &q));
    PROVERI_JEDNAKO(5, KruzniBafer_Popunjeno(&kb));

    UpisiBajtove(&kb, tok + pocetak_trece + 5, static_cast<uint32_t>(duzina - pocetak_trece - 5));
    PROVERI_JEDNAKO(1, Protokol_Izvuci(&kb, &q));
    PROVERI(IstaTela(treca, q));
    KruzniBafer_Oslobodi(&kb);
}

TEST(Protokol_PorukaPrekoKrajaBafera)
{
    // Bafer od 40 B: posle 30 B upisa i čitanja, sledeća poruka prelazi preko kraja niza.
    KruzniBafer kb;
    PROVERI(KruzniBafer_Inicijalizuj(&kb, 40));
    uint8_t smece[30] = {0};
    UpisiBajtove(&kb, smece, static_cast<uint32_t>(sizeof(smece)));
    PROVERI_JEDNAKO(30, KruzniBafer_Preskoci(&kb, 30));

    const Poruka p = PrimerZaTip(TipPoruke::STATUS);
    PROVERI_JEDNAKO(36, Posalji(&kb, &p));
    Poruka q;
    PROVERI_JEDNAKO(1, Protokol_Izvuci(&kb, &q));
    PROVERI(IstaTela(p, q));
    KruzniBafer_Oslobodi(&kb);
}

TEST(Protokol_NepoznatIInterniTipSuGreska)
{
    KruzniBafer kb;
    PROVERI(KruzniBafer_Inicijalizuj(&kb, 64));
    Poruka q;

    const uint8_t nepoznat[4] = {0x00, 0x08, 0x00, 0x01};
    UpisiBajtove(&kb, nepoznat, 4);
    PROVERI_JEDNAKO(-1, Protokol_Izvuci(&kb, &q));
    PROVERI_JEDNAKO(4, KruzniBafer_Popunjeno(&kb));  // greška ne menja bafer

    KruzniBafer_Isprazni(&kb);
    const uint8_t tick[4] = {0x00, 0x64, 0x00, 0x00};  // TICK = 100
    UpisiBajtove(&kb, tick, 4);
    PROVERI_JEDNAKO(-1, Protokol_Izvuci(&kb, &q));

    KruzniBafer_Isprazni(&kb);
    const uint8_t nula[4] = {0x00, 0x00, 0x00, 0x00};
    UpisiBajtove(&kb, nula, 4);
    PROVERI_JEDNAKO(-1, Protokol_Izvuci(&kb, &q));
    KruzniBafer_Oslobodi(&kb);
}

TEST(Protokol_PogresnaDuzinaJeGreska)
{
    KruzniBafer kb;
    PROVERI(KruzniBafer_Inicijalizuj(&kb, 64));
    Poruka q;
    const uint8_t kraca[4] = {0x00, 0x03, 0x00, 0x0B};  // POWER_REQ sa 11 umesto 12 B
    UpisiBajtove(&kb, kraca, 4);
    PROVERI_JEDNAKO(-1, Protokol_Izvuci(&kb, &q));

    KruzniBafer_Isprazni(&kb);
    const uint8_t duza[4] = {0x00, 0x07, 0x00, 0x02};  // REVOKE sa 2 umesto 1 B
    UpisiBajtove(&kb, duza, 4);
    PROVERI_JEDNAKO(-1, Protokol_Izvuci(&kb, &q));
    KruzniBafer_Oslobodi(&kb);
}

TEST(Protokol_NedozvoljenaVrednostPolja)
{
    KruzniBafer kb;
    PROVERI(KruzniBafer_Inicijalizuj(&kb, 64));
    Poruka q;

    const uint8_t los_register[4 + 9] = {0x00, 0x01, 0x00, 0x09, 0x03, 0, 0, 0, 1, 0, 0, 0, 0};
    UpisiBajtove(&kb, los_register, static_cast<uint32_t>(sizeof(los_register)));
    PROVERI_JEDNAKO(-1, Protokol_Izvuci(&kb, &q));
    PROVERI_JEDNAKO(13, KruzniBafer_Popunjeno(&kb));

    KruzniBafer_Isprazni(&kb);
    const uint8_t los_razlog[4 + 10] = {0x00, 0x04, 0x00, 0x0A, 0, 0, 0, 1, 0x00, 0x06, 0, 0, 0, 0};
    UpisiBajtove(&kb, los_razlog, static_cast<uint32_t>(sizeof(los_razlog)));
    PROVERI_JEDNAKO(-1, Protokol_Izvuci(&kb, &q));

    KruzniBafer_Isprazni(&kb);
    const uint8_t lose_odobreno[4 + 10] = {0x00, 0x04, 0x00, 0x0A, 0, 0, 0, 1, 0x02, 0x00, 0, 0, 0, 0};
    UpisiBajtove(&kb, lose_odobreno, static_cast<uint32_t>(sizeof(lose_odobreno)));
    PROVERI_JEDNAKO(-1, Protokol_Izvuci(&kb, &q));

    uint8_t buf[MAX_PORUKA_B];
    Poruka p = PrimerZaTip(TipPoruke::REGISTER);
    p.telo.reg.tip_klijenta = static_cast<Uloga>(3);
    PROVERI_JEDNAKO(-1, Protokol_Serijalizuj(&p, buf, MAX_PORUKA_B));
    p = PrimerZaTip(TipPoruke::POWER_RESP);
    p.telo.resp.odobreno = 2;
    PROVERI_JEDNAKO(-1, Protokol_Serijalizuj(&p, buf, MAX_PORUKA_B));
    p = PrimerZaTip(TipPoruke::REVOKE);
    p.telo.revoke.razlog = static_cast<Razlog>(9);
    PROVERI_JEDNAKO(-1, Protokol_Serijalizuj(&p, buf, MAX_PORUKA_B));
    KruzniBafer_Oslobodi(&kb);
}

TEST(Protokol_InternePorukeSeNeSerijalizuju)
{
    uint8_t buf[MAX_PORUKA_B];
    for (TipPoruke t : kInterniTipovi) {
        const Poruka p = Poruka_Napravi(t);
        PROVERI_JEDNAKO(-1, Protokol_Serijalizuj(&p, buf, MAX_PORUKA_B));
    }
    const Poruka nepoznata = Poruka_Napravi(TipPoruke::NEPOZNATA);
    PROVERI_JEDNAKO(-1, Protokol_Serijalizuj(&nepoznata, buf, MAX_PORUKA_B));
}

TEST(Protokol_MaliKapacitet)
{
    const Poruka p = PrimerZaTip(TipPoruke::POWER_REQ);
    uint8_t buf[MAX_PORUKA_B];
    PROVERI_JEDNAKO(-1, Protokol_Serijalizuj(&p, buf, 15));
    PROVERI_JEDNAKO(16, Protokol_Serijalizuj(&p, buf, 16));
    PROVERI_JEDNAKO(-1, Protokol_Serijalizuj(nullptr, buf, 16));
    PROVERI_JEDNAKO(-1, Protokol_Serijalizuj(&p, nullptr, 16));
}
