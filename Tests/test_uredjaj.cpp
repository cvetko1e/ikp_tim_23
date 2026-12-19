/**
 * @file test_uredjaj.cpp
 * Testovi niti T_uredjaj Potrošača (K10). Test glumi agregator na pravom TCP soketu: prihvata
 * vezu uređaja, proverava REGISTER, POWER_REQ i RELEASE i šalje REGISTER_ACK, POWER_RESP i
 * REVOKE. Pauze i rokovi su skraćeni, a provere vremena imaju široke granice.
 */

#include "konstante.h"
#include "protokol.h"
#include "soketi.h"
#include "test_okvir.h"
#include "uredjaj.h"

namespace {

constexpr uint32_t CEKANJE_MS = 3000;

/// Lažni agregator: sluša na portu koji bira sistem i drži najviše jednu vezu uređaja.
struct Lazni {
    SOCKET       slusa = INVALID_SOCKET;
    SOCKET       veza = INVALID_SOCKET;
    KruzniBafer  rx = {};
    AdresaIpPort adresa = {};
    bool         zatvorena = false;  ///< uređaj je zatvorio vezu (recv je vratio 0 ili grešku)
    bool         ok = false;

    Lazni()
    {
        slusa = Soket_Slusaj(0, Konst::LISTEN_RED);
        if (slusa == INVALID_SOCKET || !KruzniBafer_Inicijalizuj(&rx, Konst::RX_BAFER_B)) {
            return;
        }
        adresa = {"127.0.0.1", Soket_LokalniPort(slusa)};
        ok = adresa.port != 0;
    }

    ~Lazni()
    {
        Soket_Zatvori(&veza);
        Soket_Zatvori(&slusa);
        KruzniBafer_Oslobodi(&rx);
    }

    Lazni(const Lazni&) = delete;
    Lazni& operator=(const Lazni&) = delete;

    /// Zatvara trenutnu vezu sa uređajem (agregator je "pukao" ili je uređaj već završio).
    void ZatvoriVezu()
    {
        Soket_Zatvori(&veza);
        KruzniBafer_Isprazni(&rx);
        zatvorena = false;
    }

    /// Prihvata sledeću vezu uređaja.
    bool Prihvati(uint32_t ms = CEKANJE_MS)
    {
        ZatvoriVezu();
        const uint64_t rok = GetTickCount64() + ms;
        do {
            veza = Soket_Prihvati(slusa);
            if (veza != INVALID_SOCKET) {
                return true;
            }
            Sleep(1);
        } while (GetTickCount64() < rok);
        return false;
    }

    /// Jedan select + recv u RX bafer. Vraća false ako ništa nije stiglo za `ms`.
    bool Citaj(uint32_t ms)
    {
        fd_set citanje;
        FD_ZERO(&citanje);
        FD_SET(veza, &citanje);
        timeval tv = {static_cast<long>(ms / 1000), static_cast<long>(ms % 1000 * 1000)};
        if (select(0, &citanje, nullptr, nullptr, &tv) <= 0) {
            return false;
        }
        uint32_t mesto = 0;
        uint8_t* deo = KruzniBafer_SlobodanDeo(&rx, &mesto);
        const int r = recv(veza, reinterpret_cast<char*>(deo), static_cast<int>(mesto), 0);
        if (r == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK) {
            return true;
        }
        if (r <= 0) {
            zatvorena = true;
            return true;
        }
        KruzniBafer_PotvrdiUpis(&rx, static_cast<uint32_t>(r));
        return true;
    }

    /// Sledeća poruka od uređaja; false ako ne stigne za `ms` ili ako je veza zatvorena.
    bool Primi(Poruka* p, uint32_t ms = CEKANJE_MS)
    {
        const uint64_t rok = GetTickCount64() + ms;
        for (;;) {
            const int k = Protokol_Izvuci(&rx, p);
            if (k != 0) {
                return k == 1;
            }
            const uint64_t sada = GetTickCount64();
            if (zatvorena || veza == INVALID_SOCKET || sada >= rok) {
                return false;
            }
            Citaj(static_cast<uint32_t>(rok - sada < 50 ? rok - sada : 50));
        }
    }

    /// Za `ms` ne stiže nijedna poruka, a veza ostaje otvorena.
    bool Tisina(uint32_t ms)
    {
        Poruka p;
        return !Primi(&p, ms) && !zatvorena;
    }

    /// Uređaj je zatvorio vezu bez novih poruka. Posle toga test zatvara i svoju stranu.
    bool CekajKraj(uint32_t ms = CEKANJE_MS)
    {
        Poruka p;
        const bool stigla = Primi(&p, ms);
        const bool kraj = !stigla && zatvorena;
        ZatvoriVezu();
        return kraj;
    }

    bool PosaljiBajtove(const uint8_t* buf, int n)
    {
        int poslato = 0;
        const uint64_t rok = GetTickCount64() + CEKANJE_MS;
        while (poslato < n && GetTickCount64() < rok) {
            const int r = send(veza, reinterpret_cast<const char*>(buf) + poslato, n - poslato, 0);
            if (r > 0) {
                poslato += r;
            } else if (r == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK) {
                Sleep(1);
            } else {
                return false;
            }
        }
        return poslato == n;
    }

    bool Posalji(const Poruka* p)
    {
        uint8_t buf[MAX_PORUKA_B];
        const int n = Protokol_Serijalizuj(p, buf, static_cast<int>(sizeof(buf)));
        return n > 0 && PosaljiBajtove(buf, n);
    }

    /// Prima REGISTER uređaja, proverava polja i šalje REGISTER_ACK sa datim statusom.
    bool Registruj(uint32_t id, StatusRegistracije status = StatusRegistracije::PRIHVACEN)
    {
        Poruka reg;
        if (!Primi(&reg) || reg.tip != TipPoruke::REGISTER ||
            reg.telo.reg.tip_klijenta != Uloga::UREDJAJ || reg.telo.reg.id != id ||
            reg.telo.reg.budzet != 0) {
            return false;
        }
        Poruka ack = Poruka_Napravi(TipPoruke::REGISTER_ACK);
        ack.telo.ack.status = status;
        ack.telo.ack.parent_id = 7;
        return Posalji(&ack);
    }

    /// Prima POWER_REQ i proverava req_id. Vraća traženu snagu u *snaga.
    bool PrimiZahtev(uint32_t req_id, SnagaW* snaga = nullptr, uint32_t ms = CEKANJE_MS)
    {
        Poruka p;
        if (!Primi(&p, ms) || p.tip != TipPoruke::POWER_REQ || p.telo.req.req_id != req_id) {
            return false;
        }
        if (snaga != nullptr) {
            *snaga = p.telo.req.snaga;
        }
        return true;
    }

    /// Prima RELEASE za dati req_id i iznos.
    bool PrimiRelease(uint32_t req_id, SnagaW snaga)
    {
        Poruka p;
        return Primi(&p) && p.tip == TipPoruke::RELEASE && p.telo.rel.req_id == req_id &&
               p.telo.rel.snaga == snaga;
    }

    bool Odgovori(uint32_t req_id, bool odobreno, Razlog razlog, SnagaW snaga)
    {
        Poruka p = Poruka_Napravi(TipPoruke::POWER_RESP);
        p.telo.resp.req_id = req_id;
        p.telo.resp.odobreno = odobreno ? 1 : 0;
        p.telo.resp.razlog = razlog;
        p.telo.resp.snaga = odobreno ? snaga : 0;
        return Posalji(&p);
    }

    bool Opozovi()
    {
        Poruka p = Poruka_Napravi(TipPoruke::REVOKE);
        p.telo.revoke.razlog = Razlog::BEZ_RODITELJA;
        return Posalji(&p);
    }
};

/// Uređaj sa kratkim pauzama za test. Destruktor zaustavlja nit, čeka je i oslobađa sve.
struct TestUredjaj {
    HANDLE             start = nullptr;
    HANDLE             stop = nullptr;
    volatile LONG      spremnih = 0;
    volatile LONG      registrovanih = 0;
    UredjajPodesavanja pod = {};
    Uredjaj            u = {};

    TestUredjaj()
    {
        u.soket = INVALID_SOCKET;
        start = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        pod = Uredjaj_Podrazumevano();
        pod.snaga_min = 5000;
        pod.snaga_max = 5000;
        pod.zadrzavanje_ms = 50;
        pod.povezivanje_ms = 500;
        pod.ack_ms = 1000;
        pod.pauza_povezivanja_ms = 50;
        pod.pauza_posle_odbijanja_ms = 100;
        pod.najvise_pokusaja = 3;
        pod.start = start;
        pod.stop = stop;
        pod.spremnih = &spremnih;
        pod.registrovanih = &registrovanih;
    }

    ~TestUredjaj()
    {
        if (stop != nullptr) {
            SetEvent(stop);
        }
        Uredjaj_Sacekaj(&u);
        Uredjaj_Oslobodi(&u);
        if (start != nullptr) {
            CloseHandle(start);
        }
        if (stop != nullptr) {
            CloseHandle(stop);
        }
    }

    TestUredjaj(const TestUredjaj&) = delete;
    TestUredjaj& operator=(const TestUredjaj&) = delete;

    bool Pokreni(const AdresaIpPort& adresa, uint32_t id = 1000)
    {
        return start != nullptr && stop != nullptr && Uredjaj_Inicijalizuj(&u, &pod, &adresa, id) &&
               Uredjaj_Pokreni(&u);
    }

    /// Uređaj je registrovan ili je odustao.
    bool Spreman(uint32_t ms = CEKANJE_MS)
    {
        const uint64_t rok = GetTickCount64() + ms;
        while (InterlockedCompareExchange(&spremnih, 0, 0) == 0) {
            if (GetTickCount64() >= rok) {
                return false;
            }
            Sleep(1);
        }
        return true;
    }

    /// Nit je obradila `broj` odobrenja. Brojač čita atomski, jer ga nit još menja.
    bool Odobreno(uint32_t broj, uint32_t ms = CEKANJE_MS)
    {
        volatile LONG* brojac = reinterpret_cast<volatile LONG*>(&u.stat.odobreno);
        const uint64_t rok = GetTickCount64() + ms;
        while (static_cast<uint32_t>(InterlockedCompareExchange(brojac, 0, 0)) < broj) {
            if (GetTickCount64() >= rok) {
                return false;
            }
            Sleep(1);
        }
        return true;
    }

    /// Nit uređaja se završila.
    bool Zavrsio(uint32_t ms = CEKANJE_MS)
    {
        return u.nit != nullptr && WaitForSingleObject(u.nit, ms) == WAIT_OBJECT_0;
    }
};

/// Zajednički početak testa: lažni agregator prihvata uređaj, registruje ga i pušta start.
bool Pocni(Lazni* a, TestUredjaj* t, uint32_t id = 1000)
{
    if (!a->ok || !t->Pokreni(a->adresa, id) || !a->Prihvati() || !a->Registruj(id) ||
        !t->Spreman()) {
        return false;
    }
    return SetEvent(t->start) != FALSE;
}

}  // namespace

TEST(Uredjaj_NeispravnaPodesavanja)
{
    PROVERI(strcmp("ODOBREN", Ishod_Ime(IshodZahteva::ODOBREN)) == 0);
    PROVERI(strcmp("IZGUBLJEN", Ishod_Ime(IshodZahteva::IZGUBLJEN)) == 0);
    PROVERI(strcmp("?", Ishod_Ime(static_cast<IshodZahteva>(77))) == 0);

    const UredjajPodesavanja d = Uredjaj_Podrazumevano();
    PROVERI_JEDNAKO(Konst::ROK_UREDJAJA_MS, d.rok_ms);
    PROVERI_JEDNAKO(5300, d.cekanje_ms);
    PROVERI_JEDNAKO(1000, d.pauza_povezivanja_ms);
    PROVERI_JEDNAKO(2000, d.pauza_posle_odbijanja_ms);
    PROVERI(d.qpc_frekvencija > 0);

    TestUredjaj t;
    const AdresaIpPort a = {"127.0.0.1", 1};
    Uredjaj u;
    PROVERI(!Uredjaj_Inicijalizuj(&u, nullptr, &a, 1000));
    Uredjaj_Oslobodi(&u);
    Uredjaj_Oslobodi(&u);
    PROVERI(!Uredjaj_Pokreni(&u));
    Uredjaj_Sacekaj(&u);

    UredjajPodesavanja p = t.pod;
    p.zahteva = 0;
    PROVERI(!Uredjaj_Inicijalizuj(&u, &p, &a, 1000));
    p = t.pod;
    p.snaga_min = 0;
    PROVERI(!Uredjaj_Inicijalizuj(&u, &p, &a, 1000));
    p = t.pod;
    p.snaga_min = 6000;
    PROVERI(!Uredjaj_Inicijalizuj(&u, &p, &a, 1000));
    p = t.pod;
    p.stop = nullptr;
    PROVERI(!Uredjaj_Inicijalizuj(&u, &p, &a, 1000));
    PROVERI(!Uredjaj_Inicijalizuj(&u, &t.pod, nullptr, 1000));
    Uredjaj_Oslobodi(&u);

    // Uređaj čija nit nije pokrenuta ima sve zahteve neposlate, pa je izveštaj dosledan.
    p = t.pod;
    p.zahteva = 4;
    PROVERI(Uredjaj_Inicijalizuj(&u, &p, &a, 1000));
    PROVERI_JEDNAKO(4, u.stat.neposlato);
    PROVERI(u.zapisi[3].ishod == IshodZahteva::NEPOSLAT && u.zapisi[3].req_id == 0);
    Uredjaj_Oslobodi(&u);
    Uredjaj_Oslobodi(&u);
}

TEST(Uredjaj_ZajednickiPocetakOdobrenjeIRelease)
{
    Lazni a;
    TestUredjaj t;
    t.pod.zahteva = 2;
    PROVERI(a.ok);
    PROVERI(t.Pokreni(a.adresa, 1234));
    PROVERI(a.Prihvati());
    PROVERI(a.Registruj(1234));
    PROVERI(t.Spreman());
    PROVERI_JEDNAKO(1, t.registrovanih);
    PROVERI(a.Tisina(150));  // pre zajedničkog početka nema zahteva

    SetEvent(t.start);
    SnagaW snaga = 0;
    PROVERI(a.PrimiZahtev(1, &snaga));
    PROVERI_JEDNAKO(5000, snaga);
    const uint64_t odobreno = GetTickCount64();
    PROVERI(a.Odgovori(1, true, Razlog::OK, 5000));
    PROVERI(a.PrimiRelease(1, 5000));
    PROVERI(GetTickCount64() - odobreno >= 30);  // zadrzavanje_ms = 50, sat ima korak ~16 ms
    PROVERI(a.PrimiZahtev(2));
    PROVERI(a.Odgovori(2, false, Razlog::BUDZET, 0));
    PROVERI(a.CekajKraj());
    PROVERI(t.Zavrsio());

    const StatistikaUredjaja& s = t.u.stat;
    PROVERI_JEDNAKO(2, s.poslato);
    PROVERI_JEDNAKO(1, s.odobreno);
    PROVERI_JEDNAKO(1, s.odbijeno);
    PROVERI_JEDNAKO(1, s.odbijeno_po_razlogu[static_cast<int>(Razlog::BUDZET)]);
    PROVERI_JEDNAKO(1, s.release);
    PROVERI_JEDNAKO(1, s.registracija);
    PROVERI_JEDNAKO(0, s.prekida_veze);
    PROVERI_JEDNAKO(0, s.izgubljeno);
    PROVERI_JEDNAKO(0, s.neposlato);
    PROVERI_JEDNAKO(0, s.neocekivanih);
    const ZapisZahteva& z1 = t.u.zapisi[0];
    PROVERI(z1.ishod == IshodZahteva::ODOBREN);
    PROVERI_JEDNAKO(1, z1.req_id);
    PROVERI(z1.odgovor_ms >= z1.poslat_ms && z1.kraj_ms >= z1.odgovor_ms + 30);
    PROVERI(z1.kasnjenje_us > 0);
    PROVERI(!z1.opozvan && !z1.zakasneo);
    const ZapisZahteva& z2 = t.u.zapisi[1];
    PROVERI(z2.ishod == IshodZahteva::ODBIJEN);
    PROVERI(z2.razlog == Razlog::BUDZET);
    PROVERI_JEDNAKO(0, z2.kraj_ms);
}

TEST(Uredjaj_RevokeDokKoristiSnagu)
{
    Lazni a;
    TestUredjaj t;
    t.pod.zahteva = 2;
    t.pod.zadrzavanje_ms = 5000;
    PROVERI(Pocni(&a, &t));
    PROVERI(a.PrimiZahtev(1));
    PROVERI(a.Odgovori(1, true, Razlog::OK, 5000));
    Sleep(50);
    PROVERI(a.Opozovi());
    const uint64_t opozvano = GetTickCount64();
    // Posle REVOKE uređaj ne šalje RELEASE, nego odmah sledeći zahtev.
    PROVERI(a.PrimiZahtev(2));
    PROVERI(GetTickCount64() - opozvano < 1000);
    PROVERI(a.Odgovori(2, true, Razlog::OK, 5000));
    Sleep(50);
    PROVERI(a.Opozovi());
    PROVERI(a.CekajKraj());
    PROVERI(t.Zavrsio());

    const StatistikaUredjaja& s = t.u.stat;
    PROVERI_JEDNAKO(2, s.odobreno);
    PROVERI_JEDNAKO(2, s.revoke);
    PROVERI_JEDNAKO(2, s.opozvano);
    PROVERI_JEDNAKO(0, s.release);
    PROVERI(t.u.zapisi[0].opozvan && t.u.zapisi[1].opozvan);
    PROVERI(t.u.zapisi[0].kraj_ms >= t.u.zapisi[0].odgovor_ms);
}

TEST(Uredjaj_IstekZakasneloIDupliOdgovor)
{
    Lazni a;
    TestUredjaj t;
    t.pod.zahteva = 3;
    t.pod.rok_ms = 100;
    t.pod.cekanje_ms = 300;
    PROVERI(Pocni(&a, &t));
    PROVERI(a.PrimiZahtev(1));
    // Bez odgovora: posle 300 ms zahtev je izgubljen i stiže sledeći.
    PROVERI(a.PrimiZahtev(2));
    // Zakasnelo odobrenje uređaj odmah vraća.
    PROVERI(a.Odgovori(1, true, Razlog::OK, 5000));
    PROVERI(a.PrimiRelease(1, 5000));
    PROVERI(a.Odgovori(2, false, Razlog::ODOZGO, 0));
    PROVERI(a.PrimiZahtev(3));
    PROVERI(a.Odgovori(2, false, Razlog::ODOZGO, 0));  // duplikat
    PROVERI(a.Odgovori(3, true, Razlog::OK, 5000));
    PROVERI(a.PrimiRelease(3, 5000));
    PROVERI(a.CekajKraj());
    PROVERI(t.Zavrsio());

    const StatistikaUredjaja& s = t.u.stat;
    PROVERI_JEDNAKO(3, s.poslato);
    PROVERI_JEDNAKO(1, s.izgubljeno);
    PROVERI_JEDNAKO(1, s.zakasnelo);
    PROVERI_JEDNAKO(1, s.duplikata);
    PROVERI_JEDNAKO(1, s.odobreno);
    PROVERI_JEDNAKO(1, s.odbijeno);
    PROVERI_JEDNAKO(1, s.odbijeno_po_razlogu[static_cast<int>(Razlog::ODOZGO)]);
    PROVERI_JEDNAKO(2, s.release);
    const ZapisZahteva& z1 = t.u.zapisi[0];
    PROVERI(z1.ishod == IshodZahteva::IZGUBLJEN);
    PROVERI(z1.zakasneo);
    PROVERI(z1.odgovor_ms != 0 && z1.kraj_ms != 0);
    PROVERI_JEDNAKO(0, z1.kasnjenje_us);
    // Drugi zahtev je poslat tek kada je čekanje prvog (300 ms) isteklo; sat ima korak ~16 ms.
    PROVERI(t.u.zapisi[1].poslat_ms >= z1.poslat_ms + 280);
}

TEST(Uredjaj_ZakasneloOdobrenjePoslePoslednjegZahteva)
{
    Lazni a;
    TestUredjaj t;
    t.pod.rok_ms = 100;
    t.pod.cekanje_ms = 300;
    PROVERI(Pocni(&a, &t));
    PROVERI(a.PrimiZahtev(1));
    PROVERI(a.Tisina(500));  // čekanje je isteklo, a uređaj još ne zatvara vezu
    // Pre FIN-a uređaj čeka zakasneli odgovor, pa odobrenje može da vrati.
    PROVERI(a.Odgovori(1, true, Razlog::OK, 5000));
    PROVERI(a.PrimiRelease(1, 5000));
    PROVERI(a.CekajKraj());
    PROVERI(t.Zavrsio());
    PROVERI_JEDNAKO(1, t.u.stat.izgubljeno);
    PROVERI_JEDNAKO(1, t.u.stat.zakasnelo);
    PROVERI_JEDNAKO(1, t.u.stat.release);
}

TEST(Uredjaj_OdgovorPrePotvrdeNoveVezeJeNepoznat)
{
    Lazni a;
    TestUredjaj t;
    t.pod.zahteva = 2;
    PROVERI(Pocni(&a, &t, 1600));
    PROVERI(a.PrimiZahtev(1));
    a.ZatvoriVezu();
    PROVERI(a.Prihvati());
    Poruka reg;
    PROVERI(a.Primi(&reg));
    PROVERI(reg.tip == TipPoruke::REGISTER);
    // Odgovor na zahtev stare veze, i to pre REGISTER_ACK: ne sme da promeni zapis ni da
    // izazove RELEASE.
    PROVERI(a.Odgovori(1, true, Razlog::OK, 5000));
    Poruka ack = Poruka_Napravi(TipPoruke::REGISTER_ACK);
    PROVERI(a.Posalji(&ack));
    PROVERI(a.PrimiZahtev(2));
    PROVERI(a.Odgovori(2, false, Razlog::BUDZET, 0));
    PROVERI(a.CekajKraj());
    PROVERI(t.Zavrsio());
    PROVERI_JEDNAKO(1, t.u.stat.nepoznatih);
    PROVERI_JEDNAKO(0, t.u.stat.release);
    PROVERI(t.u.zapisi[0].ishod == IshodZahteva::PREKINUT);
}

TEST(Uredjaj_PrekidVezePaPonovnaRegistracija)
{
    Lazni a;
    TestUredjaj t;
    t.pod.zahteva = 2;
    PROVERI(Pocni(&a, &t, 1500));
    PROVERI(a.PrimiZahtev(1));
    a.ZatvoriVezu();  // agregator je pukao dok zahtev čeka odgovor
    PROVERI(a.Prihvati());
    PROVERI(a.Registruj(1500));
    // req_id strogo raste i preko nove veze.
    PROVERI(a.PrimiZahtev(2));
    PROVERI(a.Odgovori(2, true, Razlog::OK, 5000));
    PROVERI(a.PrimiRelease(2, 5000));
    PROVERI(a.CekajKraj());
    PROVERI(t.Zavrsio());

    const StatistikaUredjaja& s = t.u.stat;
    PROVERI_JEDNAKO(1, s.prekida_veze);
    PROVERI_JEDNAKO(2, s.registracija);
    PROVERI_JEDNAKO(1, s.prekinuto);
    PROVERI_JEDNAKO(1, s.odobreno);
    PROVERI_JEDNAKO(2, s.poslato);
    PROVERI(t.u.zapisi[0].ishod == IshodZahteva::PREKINUT);
    PROVERI_JEDNAKO(1, t.registrovanih);
}

TEST(Uredjaj_DupliIdPaPonovo)
{
    Lazni a;
    TestUredjaj t;
    PROVERI(a.ok);
    PROVERI(t.Pokreni(a.adresa, 2000));
    PROVERI(a.Prihvati());
    // Uređaj pauzu počinje tek kada primi DUPLI_ID, dakle posle ovog trenutka.
    const uint64_t odbijen = GetTickCount64();
    PROVERI(a.Registruj(2000, StatusRegistracije::DUPLI_ID));
    a.ZatvoriVezu();  // roditelj posle DUPLI_ID šalje PREKINI
    PROVERI(a.Prihvati());
    PROVERI(GetTickCount64() - odbijen >= 80);  // pauza_posle_odbijanja_ms = 100
    PROVERI(a.Registruj(2000));
    PROVERI(t.Spreman());
    SetEvent(t.start);
    PROVERI(a.PrimiZahtev(1));
    PROVERI(a.Odgovori(1, false, Razlog::BUDZET, 0));
    PROVERI(a.CekajKraj());
    PROVERI(t.Zavrsio());
    PROVERI_JEDNAKO(1, t.u.stat.odbijenih_registracija);
    PROVERI_JEDNAKO(1, t.u.stat.registracija);
    PROVERI_JEDNAKO(1, t.u.stat.odbijeno);
}

TEST(Uredjaj_GasenjeDokCekaOdgovor)
{
    Lazni a;
    TestUredjaj t;
    t.pod.zahteva = 5;
    PROVERI(Pocni(&a, &t));
    PROVERI(a.PrimiZahtev(1));
    const uint64_t pocetak = GetTickCount64();
    SetEvent(t.stop);
    PROVERI(t.Zavrsio(1000));
    PROVERI(GetTickCount64() - pocetak < 400);  // stop se vidi za najviše 100 ms
    PROVERI(a.CekajKraj());                     // bez RELEASE i novih zahteva

    const StatistikaUredjaja& s = t.u.stat;
    PROVERI_JEDNAKO(1, s.poslato);
    PROVERI_JEDNAKO(1, s.prekinuto);
    PROVERI_JEDNAKO(4, s.neposlato);
    PROVERI_JEDNAKO(0, s.release);
    PROVERI_JEDNAKO(0, s.prekida_veze);
    PROVERI(t.u.zapisi[0].ishod == IshodZahteva::PREKINUT);
    PROVERI(t.u.zapisi[1].ishod == IshodZahteva::NEPOSLAT);
    PROVERI_JEDNAKO(0, t.u.zapisi[1].req_id);
}

TEST(Uredjaj_GasenjeDokKoristiSnagu)
{
    Lazni a;
    TestUredjaj t;
    t.pod.zahteva = 2;
    t.pod.zadrzavanje_ms = 5000;
    PROVERI(Pocni(&a, &t));
    PROVERI(a.PrimiZahtev(1));
    PROVERI(a.Odgovori(1, true, Razlog::OK, 5000));
    PROVERI(t.Odobreno(1));  // nit je obradila odobrenje i sada drži snagu
    SetEvent(t.stop);
    PROVERI(t.Zavrsio(1000));
    PROVERI(a.CekajKraj());  // na gašenje uređaj ne šalje RELEASE (DIZAJN, Uredno gašenje)
    PROVERI_JEDNAKO(0, t.u.stat.release);
    PROVERI(t.u.zapisi[0].ishod == IshodZahteva::ODOBREN);
    PROVERI(t.u.zapisi[0].kraj_ms != 0);
    PROVERI(!t.u.zapisi[0].opozvan);
}

TEST(Uredjaj_NedostupanAgregatorOdustaje)
{
    SOCKET s = Soket_Slusaj(0, Konst::LISTEN_RED);
    PROVERI(s != INVALID_SOCKET);
    const AdresaIpPort adresa = {"127.0.0.1", Soket_LokalniPort(s)};
    Soket_Zatvori(&s);  // na portu niko ne sluša

    TestUredjaj t;
    t.pod.zahteva = 3;
    t.pod.najvise_pokusaja = 2;
    t.pod.povezivanje_ms = 200;
    t.pod.pauza_povezivanja_ms = 20;
    PROVERI(t.Pokreni(adresa));
    PROVERI(t.Spreman(3000));
    PROVERI_JEDNAKO(0, t.registrovanih);
    SetEvent(t.start);
    PROVERI(t.Zavrsio(1000));
    PROVERI_JEDNAKO(2, t.u.stat.neuspelih_povezivanja);
    PROVERI_JEDNAKO(0, t.u.stat.registracija);
    PROVERI_JEDNAKO(0, t.u.stat.poslato);
    PROVERI_JEDNAKO(3, t.u.stat.neposlato);
}

TEST(Uredjaj_NeocekivanePorukeIGreskaFormata)
{
    Lazni a;
    TestUredjaj t;
    t.pod.zahteva = 2;
    PROVERI(Pocni(&a, &t));
    PROVERI(a.PrimiZahtev(1));
    Poruka req = Poruka_Napravi(TipPoruke::POWER_REQ);  // pogrešan smer
    req.telo.req.req_id = 1;
    req.telo.req.snaga = 1;
    req.telo.req.rok_ms = 1;
    PROVERI(a.Posalji(&req));
    Poruka ack = Poruka_Napravi(TipPoruke::REGISTER_ACK);  // već je registrovan
    PROVERI(a.Posalji(&ack));
    PROVERI(a.Odgovori(77, false, Razlog::BUDZET, 0));  // req_id koji nije poslat
    PROVERI(a.Odgovori(1, true, Razlog::OK, 5000));
    PROVERI(a.PrimiRelease(1, 5000));
    PROVERI(a.PrimiZahtev(2));
    const uint8_t los[4] = {0x00, 0x09, 0x00, 0x00};  // nepoznat tip: uređaj zatvara vezu
    PROVERI(a.PosaljiBajtove(los, 4));
    PROVERI(a.CekajKraj());
    PROVERI(t.Zavrsio());

    const StatistikaUredjaja& s = t.u.stat;
    PROVERI_JEDNAKO(2, s.neocekivanih);
    PROVERI_JEDNAKO(1, s.nepoznatih);
    PROVERI_JEDNAKO(1, s.gresaka_protokola);
    PROVERI_JEDNAKO(1, s.prekida_veze);
    PROVERI_JEDNAKO(1, s.prekinuto);
    PROVERI(t.u.zapisi[1].ishod == IshodZahteva::PREKINUT);
}

TEST(Uredjaj_SlucajnaSnagaURasponu)
{
    Lazni a;
    TestUredjaj t;
    t.pod.zahteva = 20;
    t.pod.snaga_min = 1000;
    t.pod.snaga_max = 1003;
    t.pod.zadrzavanje_ms = 0;
    PROVERI(Pocni(&a, &t));
    SnagaW najmanja = 0xFFFFFFFFu;
    SnagaW najveca = 0;
    for (uint32_t i = 1; i <= 20; ++i) {
        SnagaW snaga = 0;
        PROVERI(a.PrimiZahtev(i, &snaga));
        PROVERI(snaga >= 1000 && snaga <= 1003);
        najmanja = snaga < najmanja ? snaga : najmanja;
        najveca = snaga > najveca ? snaga : najveca;
        PROVERI(a.Odgovori(i, true, Razlog::OK, snaga));
        PROVERI(a.PrimiRelease(i, snaga));
    }
    PROVERI(najmanja < najveca);
    PROVERI(a.CekajKraj());
    PROVERI(t.Zavrsio());
    PROVERI_JEDNAKO(20, t.u.stat.release);
}

TEST(Uredjaj_SporKlijentNeCitaPaKasnoVidiRevoke)
{
    Lazni a;
    TestUredjaj t;
    t.pod.zahteva = 4;
    t.pod.spor = true;
    t.pod.spor_ms = 400;
    PROVERI(Pocni(&a, &t));
    PROVERI(a.PrimiZahtev(1));
    PROVERI(a.Odgovori(1, true, Razlog::OK, 5000));
    // Ostale zahteve šalje jedan za drugim, bez čekanja odgovora.
    PROVERI(a.PrimiZahtev(2, nullptr, 1000));
    PROVERI(a.PrimiZahtev(3, nullptr, 1000));
    PROVERI(a.PrimiZahtev(4, nullptr, 1000));
    PROVERI(a.Odgovori(2, true, Razlog::OK, 5000));
    PROVERI(a.Odgovori(3, false, Razlog::BUDZET, 0));
    PROVERI(a.Odgovori(4, true, Razlog::OK, 5000));
    PROVERI(a.Opozovi());
    PROVERI(a.Tisina(200));  // uređaj ne čita, pa ni ne odgovara
    PROVERI(a.CekajKraj(4000));
    PROVERI(t.Zavrsio());

    const StatistikaUredjaja& s = t.u.stat;
    PROVERI_JEDNAKO(4, s.poslato);
    PROVERI_JEDNAKO(3, s.odobreno);
    PROVERI_JEDNAKO(1, s.odbijeno);
    PROVERI_JEDNAKO(3, s.opozvano);
    PROVERI_JEDNAKO(0, s.release);
    PROVERI(t.u.zapisi[0].opozvan);
    // Pauza od 400 ms počinje posle slanja četvrtog zahteva; REVOKE i odgovori pročitani su
    // tek posle nje (sat ima korak ~16 ms).
    const uint64_t pauza_od = t.u.zapisi[3].poslat_ms;
    PROVERI(t.u.zapisi[0].kraj_ms >= pauza_od + 370);
    PROVERI(t.u.zapisi[1].odgovor_ms >= pauza_od + 370);
}

TEST(Uredjaj_SporKlijentVezaPuklaPrePocetka)
{
    Lazni a;
    TestUredjaj t;
    t.pod.zahteva = 2;
    t.pod.spor = true;
    t.pod.spor_ms = 100;
    PROVERI(a.ok);
    PROVERI(t.Pokreni(a.adresa, 1700));
    PROVERI(a.Prihvati());
    PROVERI(a.Registruj(1700));
    PROVERI(t.Spreman());
    a.ZatvoriVezu();  // veza pukne dok uređaj čeka zajednički početak
    Sleep(100);
    SetEvent(t.start);
    PROVERI(a.Prihvati());
    PROVERI(a.Registruj(1700));
    PROVERI(a.PrimiZahtev(1));
    PROVERI(a.Odgovori(1, false, Razlog::BUDZET, 0));
    PROVERI(a.PrimiZahtev(2));
    PROVERI(a.Odgovori(2, false, Razlog::BUDZET, 0));
    PROVERI(a.CekajKraj());
    PROVERI(t.Zavrsio());
    PROVERI_JEDNAKO(1, t.u.stat.prekida_veze);
    PROVERI_JEDNAKO(2, t.u.stat.registracija);
    PROVERI_JEDNAKO(2, t.u.stat.poslato);
    PROVERI_JEDNAKO(2, t.u.stat.odbijeno);
}

TEST(Uredjaj_SporKlijentIstekaoPrePrekida)
{
    Lazni a;
    TestUredjaj t;
    t.pod.zahteva = 2;
    t.pod.spor = true;
    t.pod.spor_ms = 800;
    t.pod.rok_ms = 100;
    t.pod.cekanje_ms = 300;
    PROVERI(Pocni(&a, &t));
    PROVERI(a.PrimiZahtev(1));
    PROVERI(a.Odgovori(1, false, Razlog::BUDZET, 0));
    PROVERI(a.PrimiZahtev(2, nullptr, 1000));
    Sleep(500);       // čekanje drugog zahteva (300 ms) ističe dok uređaj ne čita
    a.ZatvoriVezu();  // uređaj prekid vidi tek posle pauze
    PROVERI(t.Zavrsio());
    PROVERI_JEDNAKO(1, t.u.stat.izgubljeno);
    PROVERI_JEDNAKO(0, t.u.stat.prekinuto);
    PROVERI_JEDNAKO(1, t.u.stat.prekida_veze);
    PROVERI(t.u.zapisi[1].ishod == IshodZahteva::IZGUBLJEN);
}
