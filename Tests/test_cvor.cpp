/**
 * @file test_cvor.cpp
 * Integracioni testovi čvora (K9): dva Agregatora u istom procesu sa privremenom obradom.
 * Dete se registruje kod roditelja, ponovo se povezuje kada se roditelj ugasi i ponovo pokrene
 * na istom portu, a gašenje (PODELA 5.5) se završava u roku i kada roditelj ima decu i
 * uređaje, i kada dete još pokušava da se poveže. Proverava se i zauzet port.
 */

#include "cvor.h"
#include "privremena_obrada.h"
#include "protokol.h"
#include "soketi.h"
#include "test_okvir.h"

#include <string.h>

namespace {

/// Soket koji se zatvara pri izlasku iz testa, i kada PROVERI prekine test ranije.
struct Soket {
    SOCKET s;
    explicit Soket(SOCKET soket = INVALID_SOCKET) : s(soket) {}
    ~Soket() { Soket_Zatvori(&s); }
    Soket(const Soket&) = delete;
    Soket& operator=(const Soket&) = delete;
};

/// Čeka najviše `ms` da uslov postane tačan.
template <typename Uslov>
bool Cekaj(Uslov uslov, DWORD ms)
{
    const ULONGLONG rok = GetTickCount64() + ms;
    while (!uslov()) {
        if (GetTickCount64() >= rok) {
            return uslov();
        }
        Sleep(5);
    }
    return true;
}

/// Port na kom sigurno niko ne sluša (slušanje na 0, pa zatvaranje).
uint16_t SlobodanPort()
{
    SOCKET s = Soket_Slusaj(0, 1);
    const uint16_t port = Soket_LokalniPort(s);
    Soket_Zatvori(&s);
    return port;
}

AdresaIpPort Adresa(uint16_t port)
{
    AdresaIpPort a;
    memset(&a, 0, sizeof(a));
    memcpy(a.ip, "127.0.0.1", 10);
    a.port = port;
    return a;
}

/// Jedan Agregator sa privremenom obradom. Destruktor ga uredno gasi.
struct Agregator {
    PrivremenaObrada obrada;
    Cvor             cvor;
    bool             ok;

    Agregator(uint32_t id, uint16_t port, uint16_t port_roditelja) : ok(false)
    {
        PrivremenaObrada_Inicijalizuj(&obrada, false);
        memset(&cvor, 0, sizeof(cvor));
        CvorPodesavanja pod = Cvor_Podrazumevano();
        pod.id = id;
        pod.budzet = 100000;
        pod.port = port;
        pod.roditelj = Adresa(port_roditelja);
        pod.obrada = PrivremenaObrada_Petlja;
        pod.stanje_obrade = &obrada;
        pod.pauza_ms = 100;
        pod.connect_ms = 300;
        char greska[256];
        ok = Cvor_Pokreni(&cvor, &pod, greska, sizeof(greska));
    }

    ~Agregator() { Cvor_Zaustavi(&cvor); }

    StanjeRegistracije Stanje() { return PrivremenaObrada_StanjeRoditelja(&obrada); }

    long long Brojac(volatile LONG64* b) { return InterlockedCompareExchange64(b, 0, 0); }

    Agregator(const Agregator&) = delete;
    Agregator& operator=(const Agregator&) = delete;
};

/// Uređaj koji se registruje kod agregatora i čeka REGISTER_ACK (blokirajući soket).
bool RegistrujUredjaj(Soket* u, uint16_t port, uint32_t id)
{
    const AdresaIpPort a = Adresa(port);
    u->s = Soket_Povezi(&a, 1000);
    if (u->s == INVALID_SOCKET) {
        return false;
    }
    Poruka reg = Poruka_Napravi(TipPoruke::REGISTER);
    reg.telo.reg.tip_klijenta = Uloga::UREDJAJ;
    reg.telo.reg.id = id;
    uint8_t buf[MAX_PORUKA_B];
    const int n = Protokol_Serijalizuj(&reg, buf, MAX_PORUKA_B);
    if (n <= 0 || send(u->s, reinterpret_cast<const char*>(buf), n, 0) != n) {
        return false;
    }
    // Odgovor: 4 B zaglavlja + 5 B tela REGISTER_ACK.
    const int ocekivano = ZAGLAVLJE_B + TELO_REGISTER_ACK_B;
    int primljeno = 0;
    const ULONGLONG rok = GetTickCount64() + 2000;
    while (primljeno < ocekivano && GetTickCount64() < rok) {
        const int r = recv(u->s, reinterpret_cast<char*>(buf) + primljeno, ocekivano - primljeno, 0);
        if (r > 0) {
            primljeno += r;
        } else if (r == 0 || WSAGetLastError() != WSAEWOULDBLOCK) {
            return false;
        } else {
            Sleep(5);
        }
    }
    return primljeno == ocekivano && buf[1] == static_cast<uint8_t>(TipPoruke::REGISTER_ACK);
}

/// Čeka da druga strana zatvori vezu (recv vrati 0 ili grešku), najviše `ms`.
bool CekajZatvaranje(SOCKET s, DWORD ms)
{
    return Cekaj(
        [&] {
            char b[64];
            const int r = recv(s, b, sizeof(b), 0);
            return r == 0 || (r == SOCKET_ERROR && WSAGetLastError() != WSAEWOULDBLOCK);
        },
        ms);
}

}  // namespace

TEST(Cvor_NeispravnaPodesavanja)
{
    Cvor c;
    char greska[128] = {};
    CvorPodesavanja pod = Cvor_Podrazumevano();
    PROVERI(!Cvor_Pokreni(&c, &pod, greska, sizeof(greska)));  // nema obrade, ID-ja ni budžeta
    PROVERI(greska[0] != '\0');
    Cvor_Zaustavi(&c);
    Cvor_Zaustavi(&c);
    PROVERI(!Cvor_Pokreni(&c, nullptr, nullptr, 0));
    Cvor_Zaustavi(&c);
}

TEST(Cvor_ZauzetPort)
{
    Soket zauzet(Soket_Slusaj(0, 1));
    const uint16_t port = Soket_LokalniPort(zauzet.s);
    PROVERI(port != 0);
    Agregator a(1, port, SlobodanPort());
    PROVERI(!a.ok);
}

TEST(Cvor_DeteSeRegistrujeKodRoditelja)
{
    Agregator roditelj(1, 0, SlobodanPort());  // njegov roditelj ne postoji: pokušava svakih 100 ms
    PROVERI(roditelj.ok);
    Agregator dete(2, 0, roditelj.cvor.port);
    PROVERI(dete.ok);

    // Privremena obrada menja brojače pre stanja i pre slanja ACK-a, pa su ovde već tačni.
    PROVERI(Cekaj([&] { return dete.Stanje() == StanjeRegistracije::AKTIVNA; }, 2000));
    PROVERI_JEDNAKO(1, roditelj.Brojac(&roditelj.obrada.dece_registrovano));
    PROVERI_JEDNAKO(1, dete.Brojac(&dete.obrada.roditelj_ack));
    PROVERI(roditelj.Stanje() == StanjeRegistracije::NEPOVEZAN);
    PROVERI(roditelj.Brojac(&roditelj.cvor.roditelj.pokusaja) >= 1);

    // T_tajmer radi u oba čvora.
    PROVERI(Cekaj([&] { return dete.Brojac(&dete.obrada.tickova) >= 3; }, 2000));
    PROVERI(Cekaj([&] { return roditelj.Brojac(&roditelj.obrada.tickova) >= 3; }, 2000));
}

TEST(Cvor_PonovnoPovezivanjePosleRestartaRoditelja)
{
    Agregator* roditelj = new Agregator(1, 0, SlobodanPort());
    struct Brisac {
        Agregator** a;
        ~Brisac() { delete *a; }
    } brisac = {&roditelj};
    PROVERI(roditelj->ok);
    const uint16_t port = roditelj->cvor.port;
    Agregator dete(2, 0, port);
    PROVERI(dete.ok);
    PROVERI(Cekaj([&] { return dete.Stanje() == StanjeRegistracije::AKTIVNA; }, 2000));

    // Roditelj se gasi: dete vidi PARENT_DOWN, šalje ZATVORI i pokušava ponovo svakih 100 ms.
    delete roditelj;
    roditelj = nullptr;
    PROVERI(Cekaj([&] { return dete.Stanje() == StanjeRegistracije::NEPOVEZAN; }, 2000));
    PROVERI_JEDNAKO(1, dete.Brojac(&dete.obrada.roditelj_prekida));
    const long long pre = dete.Brojac(&dete.cvor.roditelj.pokusaja);
    PROVERI(Cekaj([&] { return dete.Brojac(&dete.cvor.roditelj.pokusaja) >= pre + 2; }, 2000));

    // Novi roditelj na istom portu: dete se samo ponovo poveže i registruje.
    roditelj = new Agregator(1, port, SlobodanPort());
    PROVERI(roditelj->ok);
    PROVERI(Cekaj([&] { return dete.Stanje() == StanjeRegistracije::AKTIVNA; }, 2000));
    PROVERI_JEDNAKO(2, dete.Brojac(&dete.obrada.roditelj_ack));
    PROVERI_JEDNAKO(1, roditelj->Brojac(&roditelj->obrada.dece_registrovano));
    // T_roditelj broji vezu posle povratka iz Mreza_PredajVezu, što može biti i posle ACK-a.
    PROVERI(Cekaj([&] { return dete.Brojac(&dete.cvor.roditelj.povezivanja) == 2; }, 1000));
}

TEST(Cvor_GasenjeRoditeljaSaDecomIUredjajima)
{
    Agregator* roditelj = new Agregator(1, 0, SlobodanPort());
    struct Brisac {
        Agregator** a;
        ~Brisac() { delete *a; }
    } brisac = {&roditelj};
    PROVERI(roditelj->ok);
    const uint16_t port = roditelj->cvor.port;

    Agregator d1(2, 0, port);
    Agregator d2(3, 0, port);
    PROVERI(d1.ok);
    PROVERI(d2.ok);
    Soket uredjaji[5];
    for (uint32_t i = 0; i < 5; ++i) {
        PROVERI(RegistrujUredjaj(&uredjaji[i], port, 1000 + i));
    }
    PROVERI(Cekaj([&] { return d1.Stanje() == StanjeRegistracije::AKTIVNA &&
                               d2.Stanje() == StanjeRegistracije::AKTIVNA; }, 2000));
    PROVERI_JEDNAKO(7, roditelj->Brojac(&roditelj->obrada.dece_registrovano));

    // Uređaj koji se odjavi pre gašenja: DISCONNECT, pa ZATVORI.
    Soket_Zatvori(&uredjaji[4].s);
    PROVERI(Cekaj([&] { return roditelj->Brojac(&roditelj->obrada.dece_prekida) == 1; }, 2000));

    const ULONGLONG pocetak = GetTickCount64();
    delete roditelj;
    roditelj = nullptr;
    PROVERI(GetTickCount64() - pocetak < 1500);  // T_send ima najviše 1 s, ostalo je odmah

    for (uint32_t i = 0; i < 4; ++i) {
        PROVERI(CekajZatvaranje(uredjaji[i].s, 1000));
    }
    PROVERI(Cekaj([&] { return d1.Stanje() == StanjeRegistracije::NEPOVEZAN &&
                               d2.Stanje() == StanjeRegistracije::NEPOVEZAN; }, 2000));
}

TEST(Cvor_GasenjeDokRoditeljNijeDostupan)
{
    Agregator* a = new Agregator(5, 0, SlobodanPort());
    struct Brisac {
        Agregator** a;
        ~Brisac() { delete *a; }
    } brisac = {&a};
    PROVERI(a->ok);
    PROVERI(Cekaj([&] { return a->Brojac(&a->cvor.roditelj.pokusaja) >= 2; }, 2000));

    const ULONGLONG pocetak = GetTickCount64();
    delete a;
    a = nullptr;
    PROVERI(GetTickCount64() - pocetak < 800);  // najviše jedan connect (300 ms) u toku
}
