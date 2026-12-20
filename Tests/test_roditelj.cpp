/**
 * @file test_roditelj.cpp
 * Testovi povezivanja i gašenja T_roditelj (K9). Test glumi roditelja, T_obrada i T_send.
 * Stvarna T_io nit prima veze bez T_accept.
 */

#include "platforma.h"
#include "roditelj.h"
#include "test_okvir.h"

namespace {

constexpr DWORD CEKANJE_MS = 2000;

/// Čita brojač koji menja T_roditelj.
LONG64 Procitaj(volatile LONG64* broj)
{
    return InterlockedCompareExchange64(broj, 0, 0);
}

/// Čeka da nit započne traženi broj pokušaja ili završi traženi broj predaja.
bool Cekaj(volatile LONG64* broj, LONG64 cilj, DWORD ms = CEKANJE_MS)
{
    const uint64_t rok = GetTickCount64() + ms;
    while (Procitaj(broj) < cilj) {
        if (GetTickCount64() >= rok) {
            return false;
        }
        Sleep(1);
    }
    return true;
}

/// Poredi i broj i soket, jer Windows može da ponovi vrednost soketa.
bool IstaVeza(const IdVeze& a, const IdVeze& b)
{
    return a.broj == b.broj && a.soket == b.soket;
}

/// Obavlja posao T_send i za poruke preostale posle neuspele provere.
/// U poruci ostaje izvorni IdVeze za poređenje.
IshodReda Uzmi(Red* red, Poruka* p, DWORD ms = CEKANJE_MS)
{
    const IshodReda ishod = Red_Uzmi(red, p, ms);
    if (ishod == IshodReda::Preuzeto &&
        (p->tip == TipPoruke::PARENT_DOWN || p->tip == TipPoruke::ZATVORI)) {
        SOCKET s = p->veza.soket;
        Soket_Zatvori(&s);
    }
    return ishod;
}

/// Zatvara sokete iz preostalih poruka i oslobađa red po gašenju niti.
void Isprazni(Red* red)
{
    Poruka p;
    while (Uzmi(red, &p, 0) == IshodReda::Preuzeto) {
    }
    Red_Oslobodi(red);
}

struct Okruzenje {
    Red ulaz = {};
    Red izlaz = {};
    Mreza mreza = {};
    Roditelj r = {};
    RoditeljPodesavanja pod = Roditelj_Podrazumevano();
    SOCKET slusa = INVALID_SOCKET;
    SOCKET prihvacen = INVALID_SOCKET;
    bool ok = false;

    /// Priprema oba reda, prijem i lokalni port roditelja.
    Okruzenje()
    {
        if (!Red_Inicijalizuj(&ulaz, 64, 64) || !Red_Inicijalizuj(&izlaz, 64, 64) ||
            !Mreza_Pokreni(&mreza, &ulaz, INVALID_SOCKET)) {
            return;
        }
        slusa = Soket_Slusaj(0, Konst::LISTEN_RED);
        if (slusa == INVALID_SOCKET) {
            return;
        }
        pod.adresa = {"127.0.0.1", Soket_LokalniPort(slusa)};
        pod.id = 23;
        pod.budzet = 42000;
        pod.pauza_ms = 50;
        pod.connect_ms = 300;
        ok = pod.adresa.port != 0;
    }

    /// Aktivne veze ostaju mreži, a sokete iz PARENT_DOWN i ZATVORI zatvara test.
    ~Okruzenje()
    {
        if (izlaz.niz != nullptr) {
            Red_Zatvori(&izlaz);
        }
        Roditelj_Zaustavi(&r);
        Mreza_Oslobodi(&mreza);
        if (ulaz.niz != nullptr) {
            Isprazni(&ulaz);
        }
        if (izlaz.niz != nullptr) {
            Isprazni(&izlaz);
        }
        Soket_Zatvori(&prihvacen);
        Soket_Zatvori(&slusa);
    }

    Okruzenje(const Okruzenje&) = delete;
    Okruzenje& operator=(const Okruzenje&) = delete;

    /// Pokreće nit sa podešavanjima testa.
    bool Pokreni()
    {
        return Roditelj_Pokreni(&r, &mreza, &izlaz, &pod);
    }

    /// Prihvata jednu vezu na neblokirajućem soketu roditelja.
    bool Prihvati()
    {
        const uint64_t rok = GetTickCount64() + CEKANJE_MS;
        do {
            prihvacen = Soket_Prihvati(slusa);
            if (prihvacen != INVALID_SOCKET) {
                return true;
            }
            Sleep(1);
        } while (GetTickCount64() < rok);
        return false;
    }

    /// Proverava REGISTER i odgovarajući PARENT_UP i prihvata vezu na strani roditelja.
    bool NovaVeza(IdVeze* id)
    {
        Poruka reg;
        Poruka gore;
        if (Uzmi(&izlaz, &reg) != IshodReda::Preuzeto || reg.tip != TipPoruke::REGISTER ||
            reg.telo.reg.tip_klijenta != Uloga::AGREGATOR || reg.telo.reg.id != pod.id ||
            reg.telo.reg.budzet != pod.budzet || reg.veza.broj == 0 ||
            reg.veza.soket == INVALID_SOCKET || Uzmi(&ulaz, &gore) != IshodReda::Preuzeto ||
            gore.tip != TipPoruke::PARENT_UP || !IstaVeza(reg.veza, gore.veza)) {
            return false;
        }
        *id = reg.veza;
        return Prihvati();
    }

    /// Prekida vezu na strani roditelja i odmah po prijemu PARENT_DOWN traži novu.
    bool PrekiniIPonovoPovezi(const IdVeze& id)
    {
        Soket_Zatvori(&prihvacen);
        Poruka dole;
        if (Uzmi(&ulaz, &dole) != IshodReda::Preuzeto || dole.tip != TipPoruke::PARENT_DOWN ||
            !IstaVeza(id, dole.veza)) {
            return false;
        }
        Roditelj_PonovoPovezi(&r, &dole.veza);
        return true;
    }
};

/// Čeka da recv prijavi kraj veze ili grešku koja nije privremena.
bool Zatvoren(SOCKET s)
{
    const uint64_t rok = GetTickCount64() + 1000;
    do {
        char bajt;
        const int n = recv(s, &bajt, 1, 0);
        if (n == 0 || (n == SOCKET_ERROR && WSAGetLastError() != WSAEWOULDBLOCK)) {
            return true;
        }
        Sleep(1);
    } while (GetTickCount64() < rok);
    return false;
}

}  // namespace

/// Proverava početne vrednosti i bezbedno gašenje posle svake greške u argumentima.
TEST(Roditelj_NeispravniArgumenti)
{
    const RoditeljPodesavanja pod = Roditelj_Podrazumevano();
    PROVERI_JEDNAKO(Konst::POVEZIVANJE_PAUZA_MS, pod.pauza_ms);
    PROVERI_JEDNAKO(1000, pod.connect_ms);
    PROVERI(pod.id == 0 && pod.budzet == 0 && pod.adresa.port == 0 && pod.adresa.ip[0] == 0);

    Okruzenje o;
    PROVERI(o.ok);
    const IdVeze stara = {INVALID_SOCKET, 1};
    Roditelj_PonovoPovezi(&o.r, &stara);
    PROVERI(!Roditelj_Pokreni(nullptr, &o.mreza, &o.izlaz, &o.pod));
    PROVERI(!Roditelj_Pokreni(&o.r, nullptr, &o.izlaz, &o.pod));
    Roditelj_Zaustavi(&o.r);
    PROVERI(!Roditelj_Pokreni(&o.r, &o.mreza, nullptr, &o.pod));
    Roditelj_Zaustavi(&o.r);
    PROVERI(!Roditelj_Pokreni(&o.r, &o.mreza, &o.izlaz, nullptr));
    Roditelj_Zaustavi(&o.r);

    const RoditeljPodesavanja ispravno = o.pod;
    o.pod.pauza_ms = 0;
    PROVERI(!o.Pokreni());
    Roditelj_Zaustavi(&o.r);
    o.pod = ispravno;
    o.pod.connect_ms = 0;
    PROVERI(!o.Pokreni());
    Roditelj_Zaustavi(&o.r);
    o.pod = ispravno;
    o.pod.id = 0;
    PROVERI(!o.Pokreni());
    Roditelj_Zaustavi(&o.r);
    o.pod = ispravno;
    o.pod.budzet = 0;
    PROVERI(!o.Pokreni());
    Roditelj_Zaustavi(&o.r);
    Roditelj_Zaustavi(&o.r);
}

/// Jedna registracija i brzo gašenje dok nit čeka zahtev za novu vezu.
TEST(Roditelj_RegistracijaIGasenje)
{
    Okruzenje o;
    PROVERI(o.ok && o.Pokreni());
    IdVeze id;
    PROVERI(o.NovaVeza(&id));
    Poruka p;
    PROVERI(Uzmi(&o.izlaz, &p, 100) == IshodReda::Isteklo);
    PROVERI_JEDNAKO(1, Procitaj(&o.r.povezivanja));
    const uint64_t pocetak = GetTickCount64();
    Roditelj_Zaustavi(&o.r);
    PROVERI(GetTickCount64() - pocetak < 200);
    PROVERI_JEDNAKO(1, o.r.pokusaja);
    char bajt;
    PROVERI(recv(o.prihvacen, &bajt, 1, 0) == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK);
}

/// Pokušaji uključuju vreme za connect i pauzu sve dok roditelj ne počne da sluša.
TEST(Roditelj_NaknadnoSlusanje)
{
    Okruzenje o;
    PROVERI(o.ok);
    Soket_Zatvori(&o.slusa);
    o.pod.connect_ms = 60;
    const uint64_t pocetak = GetTickCount64();
    PROVERI(o.Pokreni());
    PROVERI(Cekaj(&o.r.pokusaja, 3));
    PROVERI(GetTickCount64() - pocetak >= 80);
    PROVERI_JEDNAKO(0, Red_Broj(&o.izlaz));
    o.slusa = Soket_Slusaj(o.pod.adresa.port, Konst::LISTEN_RED);
    PROVERI(o.slusa != INVALID_SOCKET);
    IdVeze id;
    PROVERI(o.NovaVeza(&id));
    PROVERI(Cekaj(&o.r.povezivanja, 1));
}

/// PARENT_DOWN prenosi vlasništvo nad starim soketom, a nova veza dobija veći broj.
TEST(Roditelj_PonovnoPovezivanje)
{
    Okruzenje o;
    PROVERI(o.ok && o.Pokreni());
    IdVeze prva;
    PROVERI(o.NovaVeza(&prva));
    PROVERI(o.PrekiniIPonovoPovezi(prva));
    IdVeze druga;
    PROVERI(o.NovaVeza(&druga));
    PROVERI(druga.broj > prva.broj);
    PROVERI(Cekaj(&o.r.povezivanja, 2));
    PROVERI_JEDNAKO(2, Procitaj(&o.r.pokusaja));
}

/// Ni posle trenutnog prekida nova veza ne sme da krene pre isteka razmaka (PODELA 5.1).
TEST(Roditelj_RazmakIzmedjuPokusaja)
{
    Okruzenje o;
    PROVERI(o.ok);
    o.pod.pauza_ms = 400;
    const uint64_t pocetak = GetTickCount64();
    PROVERI(o.Pokreni());
    IdVeze prva;
    PROVERI(o.NovaVeza(&prva));
    PROVERI(o.PrekiniIPonovoPovezi(prva));
    PROVERI(Cekaj(&o.r.pokusaja, 2, 3000));
    const uint64_t proslo = GetTickCount64() - pocetak;
    PROVERI(proslo >= o.pod.pauza_ms - 30 && proslo <= 3000);
    IdVeze druga;
    PROVERI(o.NovaVeza(&druga));
    PROVERI(druga.broj > prva.broj);
}

/// Gašenje prekida čekanje razmaka pre nego što počne drugi pokušaj.
TEST(Roditelj_GasenjeTokomRazmaka)
{
    Okruzenje o;
    PROVERI(o.ok);
    o.pod.pauza_ms = 5000;
    PROVERI(o.Pokreni());
    IdVeze prva;
    PROVERI(o.NovaVeza(&prva));
    PROVERI(o.PrekiniIPonovoPovezi(prva));

    // T_roditelj resetuje događaj `ponovo` kada preuzme zahtev, pre čekanja razmaka.
    const uint64_t rok = GetTickCount64() + CEKANJE_MS;
    while (WaitForSingleObject(o.r.ponovo, 0) != WAIT_TIMEOUT) {
        PROVERI(GetTickCount64() < rok);
        Sleep(1);
    }
    PROVERI(WaitForSingleObject(o.r.nit, 0) == WAIT_TIMEOUT);
    const uint64_t pocetak = GetTickCount64();
    Roditelj_Zaustavi(&o.r);
    PROVERI(GetTickCount64() - pocetak < 300);
    PROVERI_JEDNAKO(1, o.r.pokusaja);
}

/// Pogrešan broj i nula ne bude nit koja ima aktivnu vezu.
TEST(Roditelj_PogresanBroj)
{
    Okruzenje o;
    PROVERI(o.ok && o.Pokreni());
    IdVeze id;
    PROVERI(o.NovaVeza(&id));
    const LONG64 pre = Procitaj(&o.r.pokusaja);
    ++id.broj;
    Roditelj_PonovoPovezi(&o.r, &id);
    id.broj = 0;
    Roditelj_PonovoPovezi(&o.r, &id);
    Poruka p;
    PROVERI(Uzmi(&o.izlaz, &p, 300) == IshodReda::Isteklo);
    PROVERI_JEDNAKO(pre, Procitaj(&o.r.pokusaja));
}

/// Bez T_io svaki REGISTER prati ZATVORI. Stop prekida pauzu posle drugog pokušaja.
TEST(Roditelj_NeuspelaPredajaIGasenjeUPauzi)
{
    Okruzenje o;
    PROVERI(o.ok);
    Mreza_ZaustaviIo(&o.mreza);
    o.pod.pauza_ms = 400;
    const uint64_t pocetak = GetTickCount64();
    PROVERI(o.Pokreni());
    for (int i = 1; i <= 2; ++i) {
        Poruka reg;
        Poruka zatvori;
        PROVERI(Uzmi(&o.izlaz, &reg) == IshodReda::Preuzeto);
        PROVERI(reg.tip == TipPoruke::REGISTER);
        PROVERI(Uzmi(&o.izlaz, &zatvori) == IshodReda::Preuzeto);
        PROVERI(zatvori.tip == TipPoruke::ZATVORI && IstaVeza(reg.veza, zatvori.veza));
        PROVERI(Procitaj(&o.r.neuspelih_predaja) >= i);
        Roditelj_PonovoPovezi(&o.r, &reg.veza);
    }
    PROVERI(GetTickCount64() - pocetak >= 350);
    const uint64_t kraj = GetTickCount64();
    Roditelj_Zaustavi(&o.r);
    PROVERI(GetTickCount64() - kraj < 200);
    // Treći pokušaj je moguć ako testna nit nije stigla do Zaustavi pre isteka pauze.
    PROVERI(Procitaj(&o.r.pokusaja) >= 2 && Procitaj(&o.r.pokusaja) <= 3);
    PROVERI_JEDNAKO(0, o.r.povezivanja);
}

/// Kada REGISTER ne može u zatvoren red, nit sama zatvara soket i izlazi.
TEST(Roditelj_ZatvorenIzlaz)
{
    Okruzenje o;
    PROVERI(o.ok);
    Red_Zatvori(&o.izlaz);
    PROVERI(o.Pokreni());
    PROVERI(o.Prihvati());
    PROVERI(WaitForSingleObject(o.r.nit, CEKANJE_MS) == WAIT_OBJECT_0);
    PROVERI(Zatvoren(o.prihvacen));
    const uint64_t pocetak = GetTickCount64();
    Roditelj_Zaustavi(&o.r);
    PROVERI(GetTickCount64() - pocetak < 200);
    PROVERI_JEDNAKO(1, o.r.pokusaja);
    PROVERI_JEDNAKO(0, o.r.povezivanja);
    PROVERI_JEDNAKO(0, Red_Broj(&o.izlaz));
    PROVERI_JEDNAKO(0, Red_Broj(&o.ulaz));
}
