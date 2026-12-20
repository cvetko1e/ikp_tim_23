#include "platforma.h"

#include "red.h"
#include "test_okvir.h"

/// Pravi zahtev čiji se pošiljalac i redni broj mogu proveriti posle preuzimanja.
static Poruka Zahtev(uint32_t id, uint32_t redni_broj)
{
    Poruka p = Poruka_Napravi(TipPoruke::POWER_REQ);
    p.telo.req.req_id = redni_broj;
    p.telo.req.snaga = id;
    return p;
}

/// Proverava granice kapaciteta, uključujući prostor za SHUTDOWN.
TEST(Red_NeispravanKapacitet)
{
    Red red;
    PROVERI(!Red_Inicijalizuj(&red, 0, 1));
    PROVERI(!Red_Inicijalizuj(&red, 3, 2));
    PROVERI(!Red_Inicijalizuj(&red, 1, UINT32_MAX));
}

/// Izmene izvorne poruke ne utiču na kopije u redu.
TEST(Red_KopijePoRedosleduUpisa)
{
    Red red;
    PROVERI(Red_Inicijalizuj(&red, 3, 3));
    Poruka p = Zahtev(7, 1);
    PROVERI_JEDNAKO(0, Red_Broj(&red));
    PROVERI_JEDNAKO(IshodReda::Isteklo, Red_Uzmi(&red, &p, 0));
    for (uint32_t i = 1; i <= 3; ++i) {
        p.telo.req.req_id = i;
        p.trag = 10 * i;
        PROVERI(Red_Stavi(&red, &p));
    }
    PROVERI_JEDNAKO(3, Red_Broj(&red));
    for (uint32_t i = 1; i <= 3; ++i) {
        PROVERI_JEDNAKO(IshodReda::Preuzeto, Red_Uzmi(&red, &p, 0));
        PROVERI_JEDNAKO(TipPoruke::POWER_REQ, p.tip);
        PROVERI_JEDNAKO(i, p.telo.req.req_id);
        PROVERI_JEDNAKO(7, p.telo.req.snaga);
        PROVERI_JEDNAKO(10 * i, p.trag);
    }
    PROVERI_JEDNAKO(0, Red_Broj(&red));
    Red_Oslobodi(&red);
}

/// Pomera glavu do kraja niza pa proširuje red čije su poruke u dva dela.
TEST(Red_ProsirenjePoslePrelaskaPrekoKraja)
{
    Red red;
    PROVERI(Red_Inicijalizuj(&red, 2, 5));
    const uint32_t pocetni = red.kapacitet;
    Poruka izlaz = {};
    for (uint32_t i = 0; i < 7; ++i) {
        const Poruka p = Zahtev(1, i);
        PROVERI(Red_Stavi(&red, &p));
        PROVERI(red.kapacitet > Red_Broj(&red));
        if (i == 1 || i == 2) {
            PROVERI_JEDNAKO(IshodReda::Preuzeto, Red_Uzmi(&red, &izlaz, 0));
            PROVERI_JEDNAKO(i - 1, izlaz.telo.req.req_id);
        }
    }
    PROVERI(red.kapacitet > pocetni);
    PROVERI_JEDNAKO(5, Red_Broj(&red));
    for (uint32_t i = 2; i < 7; ++i) {
        PROVERI_JEDNAKO(IshodReda::Preuzeto, Red_Uzmi(&red, &izlaz, 0));
        PROVERI_JEDNAKO(i, izlaz.telo.req.req_id);
    }
    Red_Oslobodi(&red);
}

/// Posle zatvaranja ostaju dostupne sve ranije upisane poruke.
TEST(Red_PraznjenjePosleZatvaranja)
{
    Red red;
    PROVERI(Red_Inicijalizuj(&red, 2, 2));
    Poruka p = Poruka_Napravi(TipPoruke::TICK);
    PROVERI(Red_Stavi(&red, &p));
    p = Poruka_Napravi(TipPoruke::DISCONNECT);
    PROVERI(Red_Stavi(&red, &p));
    Red_Zatvori(&red);
    PROVERI(!Red_Stavi(&red, &p));
    PROVERI(!Red_ZavrsiUlaz(&red));
    PROVERI_JEDNAKO(2, Red_Broj(&red));
    PROVERI_JEDNAKO(IshodReda::Preuzeto, Red_Uzmi(&red, &p, 0));
    PROVERI_JEDNAKO(TipPoruke::TICK, p.tip);
    PROVERI_JEDNAKO(IshodReda::Preuzeto, Red_Uzmi(&red, &p, INFINITE));
    PROVERI_JEDNAKO(TipPoruke::DISCONNECT, p.tip);
    PROVERI_JEDNAKO(IshodReda::Zatvoreno, Red_Uzmi(&red, &p, 0));
    Red_Oslobodi(&red);
}

/// Pun red prima tačno jedan SHUTDOWN na kraju, u istom nizu.
TEST(Red_ZavrsiUlazNaPunomRedu)
{
    Red red;
    PROVERI(Red_Inicijalizuj(&red, 1, 2));
    Poruka p = Zahtev(1, 10);
    PROVERI(Red_Stavi(&red, &p));
    p.telo.req.req_id = 11;
    PROVERI(Red_Stavi(&red, &p));
    const Poruka* niz = red.niz;
    PROVERI(Red_ZavrsiUlaz(&red));
    PROVERI(red.niz == niz);
    PROVERI(!Red_ZavrsiUlaz(&red));
    PROVERI(!Red_Stavi(&red, &p));
    PROVERI_JEDNAKO(3, Red_Broj(&red));
    for (uint32_t i = 10; i <= 11; ++i) {
        PROVERI_JEDNAKO(IshodReda::Preuzeto, Red_Uzmi(&red, &p, 0));
        PROVERI_JEDNAKO(TipPoruke::POWER_REQ, p.tip);
        PROVERI_JEDNAKO(i, p.telo.req.req_id);
    }
    PROVERI_JEDNAKO(IshodReda::Preuzeto, Red_Uzmi(&red, &p, 0));
    PROVERI_JEDNAKO(TipPoruke::SHUTDOWN, p.tip);
    PROVERI(p.veza.soket == INVALID_SOCKET);
    PROVERI_JEDNAKO(IshodReda::Zatvoreno, Red_Uzmi(&red, &p, INFINITE));
    Red_Oslobodi(&red);
}

/// Podaci za jedan blokirajući poziv. Rezultat se čita tek po završetku niti.
struct Cekanje {
    Red* red;
    DWORD timeout_ms = INFINITE;
    HANDLE pocela = nullptr;
    HANDLE nit = nullptr;
    IshodReda ishod = IshodReda::Preuzeto;
    ULONGLONG trajanje = 0;
    bool upisano = false;

    /// Pokreće nit i proverava da je započela poziv, ali da se još nije vratila.
    bool Pokreni(LPTHREAD_START_ROUTINE posao)
    {
        pocela = CreateEvent(nullptr, TRUE, FALSE, nullptr);
        if (pocela == nullptr) {
            return false;
        }
        nit = CreateThread(nullptr, 0, posao, this, 0, nullptr);
        return nit != nullptr && WaitForSingleObject(pocela, 2000) == WAIT_OBJECT_0
            && WaitForSingleObject(nit, 30) == WAIT_TIMEOUT;
    }

    /// Zatvara i oslobađa red čak i kada PROVERI prekine test pre završetka niti.
    ~Cekanje()
    {
        Red_Zatvori(red);
        if (nit != nullptr) {
            if (WaitForSingleObject(nit, 0) == WAIT_TIMEOUT) {
                // Omogući izlazak iz testa i ako je izostalo buđenje pri zatvaranju.
                WakeAllConditionVariable(&red->nije_prazan);
                WakeAllConditionVariable(&red->nije_pun);
                WaitForSingleObject(nit, INFINITE);
            }
            CloseHandle(nit);
        }
        if (pocela != nullptr) {
            CloseHandle(pocela);
        }
        Red_Oslobodi(red);
    }
};

/// Pomoćna nit meri trajanje preuzimanja iz praznog reda.
static DWORD WINAPI CekajPoruku(void* parametar)
{
    Cekanje* c = static_cast<Cekanje*>(parametar);
    Poruka p;
    PROVERI_NIT(SetEvent(c->pocela) != FALSE);
    const ULONGLONG pocetak = GetTickCount64();
    c->ishod = Red_Uzmi(c->red, &p, c->timeout_ms);
    c->trajanje = GetTickCount64() - pocetak;
    return 0;
}

/// Pomoćna nit pokušava da doda drugi zahtev u pun red.
static DWORD WINAPI CekajMesto(void* parametar)
{
    Cekanje* c = static_cast<Cekanje*>(parametar);
    const Poruka p = Zahtev(1, 2);
    PROVERI_NIT(SetEvent(c->pocela) != FALSE);
    c->upisano = Red_Stavi(c->red, &p);
    return 0;
}

/// Buđenja bez nove poruke ne smeju da pokrenu ceo rok iznova.
TEST(Red_IstekVremenaUzLaznaBudjenja)
{
    Red red;
    PROVERI(Red_Inicijalizuj(&red, 1, 1));
    Cekanje c{&red, 120};
    PROVERI(c.Pokreni(CekajPoruku));
    for (int i = 0; i < 60 && WaitForSingleObject(c.nit, 10) == WAIT_TIMEOUT; ++i) {
        WakeConditionVariable(&red.nije_prazan);
    }
    PROVERI_JEDNAKO(WAIT_OBJECT_0, WaitForSingleObject(c.nit, 0));
    PROVERI_JEDNAKO(IshodReda::Isteklo, c.ishod);
    PROVERI(c.trajanje >= 100 && c.trajanje < 600);
}

/// Zatvaranje praznog reda prekida neograničeno čekanje potrošača.
TEST(Red_ZatvaranjeBudiPotrosaca)
{
    Red red;
    PROVERI(Red_Inicijalizuj(&red, 1, 1));
    Cekanje c{&red};
    PROVERI(c.Pokreni(CekajPoruku));
    Red_Zatvori(&red);
    PROVERI_JEDNAKO(WAIT_OBJECT_0, WaitForSingleObject(c.nit, 2000));
    PROVERI_JEDNAKO(IshodReda::Zatvoreno, c.ishod);
}

/// Uzimanje prve poruke oslobađa mesto za blokiranog proizvođača.
TEST(Red_UzimanjeBudiProizvodjaca)
{
    Red red;
    PROVERI(Red_Inicijalizuj(&red, 1, 1));
    Cekanje c{&red};
    Poruka p = Zahtev(1, 1);
    PROVERI(Red_Stavi(&red, &p));
    PROVERI(c.Pokreni(CekajMesto));
    PROVERI_JEDNAKO(IshodReda::Preuzeto, Red_Uzmi(&red, &p, 0));
    PROVERI_JEDNAKO(1, p.telo.req.req_id);
    PROVERI_JEDNAKO(WAIT_OBJECT_0, WaitForSingleObject(c.nit, 2000));
    PROVERI(c.upisano);
    PROVERI_JEDNAKO(IshodReda::Preuzeto, Red_Uzmi(&red, &p, 0));
    PROVERI_JEDNAKO(2, p.telo.req.req_id);
}

/// Zatvaranje punog reda vraća false proizvođaču i čuva prvu poruku.
TEST(Red_ZatvaranjeBudiProizvodjaca)
{
    Red red;
    PROVERI(Red_Inicijalizuj(&red, 1, 1));
    Cekanje c{&red};
    Poruka p = Zahtev(1, 1);
    PROVERI(Red_Stavi(&red, &p));
    PROVERI(c.Pokreni(CekajMesto));
    Red_Zatvori(&red);
    PROVERI_JEDNAKO(WAIT_OBJECT_0, WaitForSingleObject(c.nit, 2000));
    PROVERI(!c.upisano);
    PROVERI_JEDNAKO(IshodReda::Preuzeto, Red_Uzmi(&red, &p, 0));
    PROVERI_JEDNAKO(1, p.telo.req.req_id);
    PROVERI_JEDNAKO(IshodReda::Zatvoreno, Red_Uzmi(&red, &p, 0));
}

/// Zatvaranje ulaza koristi rezervu i odbija upis koji već čeka na punom redu.
TEST(Red_ZavrsiUlazBudiProizvodjaca)
{
    Red red;
    PROVERI(Red_Inicijalizuj(&red, 1, 1));
    Cekanje c{&red};
    Poruka p = Zahtev(1, 1);
    PROVERI(Red_Stavi(&red, &p));
    PROVERI(c.Pokreni(CekajMesto));
    PROVERI(Red_ZavrsiUlaz(&red));
    PROVERI_JEDNAKO(WAIT_OBJECT_0, WaitForSingleObject(c.nit, 2000));
    PROVERI(!c.upisano);
    PROVERI_JEDNAKO(IshodReda::Preuzeto, Red_Uzmi(&red, &p, 0));
    PROVERI_JEDNAKO(1, p.telo.req.req_id);
    PROVERI_JEDNAKO(IshodReda::Preuzeto, Red_Uzmi(&red, &p, 0));
    PROVERI_JEDNAKO(TipPoruke::SHUTDOWN, p.tip);
    PROVERI_JEDNAKO(IshodReda::Zatvoreno, Red_Uzmi(&red, &p, 0));
}

namespace {
constexpr uint32_t BROJ_PROIZVODJACA = 4;
constexpr uint32_t PORUKA_PO_PROIZVODJACU = 10000;
}  // namespace

struct Proizvodjac {
    Red* red;
    uint32_t id;
};

/// Svaka pomoćna nit šalje svoj niz uzastopnih rednih brojeva.
static DWORD WINAPI SaljiZahteve(void* parametar)
{
    const Proizvodjac* proizvodjac = static_cast<Proizvodjac*>(parametar);
    for (uint32_t i = 0; i < PORUKA_PO_PROIZVODJACU; ++i) {
        const Poruka p = Zahtev(proizvodjac->id, i);
        const bool upisano = Red_Stavi(proizvodjac->red, &p);
        PROVERI_NIT(upisano);
        if (!upisano) {
            break;
        }
    }
    return 0;
}

/// Glavna nit proverava svaki redni broj. Na grešku se vraća testu koji čeka sve niti.
static void ProveriZahteve(Red* red)
{
    uint32_t sledeci[BROJ_PROIZVODJACA] = {};
    for (uint32_t i = 0; i < BROJ_PROIZVODJACA * PORUKA_PO_PROIZVODJACU; ++i) {
        Poruka p;
        PROVERI_JEDNAKO(IshodReda::Preuzeto, Red_Uzmi(red, &p, 2000));
        PROVERI_JEDNAKO(TipPoruke::POWER_REQ, p.tip);
        const uint32_t id = p.telo.req.snaga;
        PROVERI(id < BROJ_PROIZVODJACA);
        PROVERI_JEDNAKO(sledeci[id], p.telo.req.req_id);
        ++sledeci[id];
    }
    for (uint32_t id = 0; id < BROJ_PROIZVODJACA; ++id) {
        PROVERI_JEDNAKO(PORUKA_PO_PROIZVODJACU, sledeci[id]);
    }
}

/// Četiri proizvođača dele mali red sa jednim potrošačem bez gubitaka i duplikata.
TEST(Red_CetiriProizvodjacaJedanPotrosac)
{
    Red red;
    PROVERI(Red_Inicijalizuj(&red, 4, 128));
    Proizvodjac podaci[BROJ_PROIZVODJACA] = {};
    HANDLE niti[BROJ_PROIZVODJACA] = {};
    uint32_t broj = 0;
    for (; broj < BROJ_PROIZVODJACA; ++broj) {
        podaci[broj] = {&red, broj};
        niti[broj] = CreateThread(nullptr, 0, SaljiZahteve, &podaci[broj], 0, nullptr);
        if (niti[broj] == nullptr) {
            break;
        }
    }
    if (broj == BROJ_PROIZVODJACA) {
        ProveriZahteve(&red);
    }

    Red_Zatvori(&red);
    for (uint32_t i = 0; i < broj; ++i) {
        WaitForSingleObject(niti[i], INFINITE);
        CloseHandle(niti[i]);
    }
    const uint32_t preostalo = Red_Broj(&red);
    Red_Oslobodi(&red);
    PROVERI_JEDNAKO(BROJ_PROIZVODJACA, broj);
    PROVERI_JEDNAKO(0, preostalo);
}

/// Ponovljeno oslobađanje istog reda je bezbedno.
TEST(Red_OslobodiDvaput)
{
    Red red;
    PROVERI(Red_Inicijalizuj(&red, 1, 1));
    Red_Oslobodi(&red);
    PROVERI(red.niz == nullptr);
    Red_Oslobodi(&red);
}

TEST(Red_JeZatvorenRazlikujeZatvaranje)
{
    Red red;
    PROVERI(Red_Inicijalizuj(&red, 2, 4));
    PROVERI(!Red_JeZatvoren(&red));
    PROVERI(Red_ZavrsiUlaz(&red));
    PROVERI(Red_JeZatvoren(&red));
    const Poruka p = Poruka_Napravi(TipPoruke::TICK);
    PROVERI(!Red_Stavi(&red, &p));
    Red_Oslobodi(&red);

    PROVERI(Red_Inicijalizuj(&red, 2, 4));
    Red_Zatvori(&red);
    PROVERI(Red_JeZatvoren(&red));
    Red_Oslobodi(&red);
}
