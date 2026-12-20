/**
 * @file test_soketi.cpp
 * Testovi soket sloja (K6): slušanje, povezivanje sa ograničenim čekanjem, neblokirajući
 * režim i TCP_NODELAY, prenos u oba smera i UDP buđenje niti koja čeka u select().
 */

#include "soketi.h"
#include "konstante.h"
#include "test_okvir.h"

#include <string.h>

namespace {

struct TestSoket {
    SOCKET s = INVALID_SOCKET;

    /// Zatvara soket i kada PROVERI prekine test.
    ~TestSoket()
    {
        Soket_Zatvori(&s);
    }
};

/// Vraća rezultat select() za čitanje jednog soketa, bez čekanja ako je rok nula.
int CekajCitanje(SOCKET s, long sekunde)
{
    fd_set citanje;
    FD_ZERO(&citanje);
    FD_SET(s, &citanje);
    timeval vreme = {sekunde, 0};
    return select(0, &citanje, nullptr, nullptr, &vreme);
}

/// Otvara oba kraja lokalne TCP veze i čeka do sekunde na prihvatanje.
bool PoveziPar(TestSoket* klijent, TestSoket* server)
{
    TestSoket slusa{Soket_Slusaj(0, Konst::LISTEN_RED)};
    if (slusa.s == INVALID_SOCKET) {
        return false;
    }
    const AdresaIpPort adresa = {"127.0.0.1", Soket_LokalniPort(slusa.s)};
    klijent->s = Soket_Povezi(&adresa, 1000);
    if (klijent->s == INVALID_SOCKET || CekajCitanje(slusa.s, 1) != 1) {
        return false;
    }
    server->s = Soket_Prihvati(slusa.s);
    return server->s != INVALID_SOCKET;
}

/// Proverava TCP_NODELAY i ponašanje recv() kada još nema podataka.
void ProveriPodesavanja(SOCKET s)
{
    int vrednost = 0;
    int duzina = static_cast<int>(sizeof(vrednost));
    PROVERI_JEDNAKO(0, getsockopt(s, IPPROTO_TCP, TCP_NODELAY,
                                  reinterpret_cast<char*>(&vrednost), &duzina));
    PROVERI_JEDNAKO(1, vrednost);

    // Ako je soket greškom blokirajući, ograniči trajanje testa.
    const DWORD rok = 1000;
    PROVERI_JEDNAKO(0, setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&rok),
                                  static_cast<int>(sizeof(rok))));
    char bajt;
    PROVERI_JEDNAKO(SOCKET_ERROR, recv(s, &bajt, 1, 0));
    PROVERI_JEDNAKO(WSAEWOULDBLOCK, WSAGetLastError());
}

/// Proverava sve poslate bajtove i kada ih recv() vrati u više delova.
void ProveriPrenos(SOCKET od, SOCKET ka)
{
    const char poruka[] = {'A', 'B', 0, 'C'};
    const int duzina = static_cast<int>(sizeof(poruka));
    PROVERI_JEDNAKO(duzina, send(od, poruka, duzina, 0));
    char primljeno[sizeof(poruka)];
    int ukupno = 0;
    while (ukupno < duzina) {
        PROVERI_JEDNAKO(1, CekajCitanje(ka, 1));
        const int n = recv(ka, primljeno + ukupno, duzina - ukupno, 0);
        PROVERI(n > 0);
        ukupno += n;
    }
    PROVERI_JEDNAKO(0, memcmp(poruka, primljeno, sizeof(poruka)));
}

}  // namespace

/// Sistemski port je zauzet, a accept() se odmah vraća dok nema novih veza.
TEST(Soket_SlusajNaSlobodnomPortu)
{
    TestSoket slusa{Soket_Slusaj(0, Konst::LISTEN_RED)};
    PROVERI(slusa.s != INVALID_SOCKET);
    const uint16_t port = Soket_LokalniPort(slusa.s);
    PROVERI(port != 0);
    TestSoket drugi{Soket_Slusaj(port, Konst::LISTEN_RED)};
    const int greska = WSAGetLastError();
    PROVERI(drugi.s == INVALID_SOCKET);
    PROVERI(greska == WSAEADDRINUSE || greska == WSAEACCES);
    TestSoket veza{Soket_Prihvati(slusa.s)};
    PROVERI(veza.s == INVALID_SOCKET);
    PROVERI_JEDNAKO(WSAEWOULDBLOCK, WSAGetLastError());
}

/// I klijent i prihvaćena veza su neblokirajući, bez Nagle algoritma, i prenose podatke.
TEST(Soket_PodesavanjaIDvosmerniPrenos)
{
    TestSoket klijent, server;
    PROVERI(PoveziPar(&klijent, &server));
    ProveriPodesavanja(klijent.s);
    ProveriPodesavanja(server.s);
    ProveriPrenos(klijent.s, server.s);
    ProveriPrenos(server.s, klijent.s);
}

/// Mali prijemni bafer (spor klijent) važi od početka veze: druga strana može da preda kernelu
/// samo ograničenu količinu podataka koje klijent ne čita, pa ostatak čeka u njenom baferu.
TEST(Soket_PoveziSaMalimPrijemnimBaferom)
{
    TestSoket slusa{Soket_Slusaj(0, Konst::LISTEN_RED)};
    PROVERI(slusa.s != INVALID_SOCKET);
    const AdresaIpPort adresa = {"127.0.0.1", Soket_LokalniPort(slusa.s)};
    TestSoket klijent{Soket_Povezi(&adresa, 1000, 4096)};
    PROVERI(klijent.s != INVALID_SOCKET);
    PROVERI_JEDNAKO(1, CekajCitanje(slusa.s, 1));
    TestSoket server{Soket_Prihvati(slusa.s)};
    PROVERI(server.s != INVALID_SOCKET);

    int velicina = 0;
    int duzina = static_cast<int>(sizeof(velicina));
    PROVERI_JEDNAKO(0, getsockopt(klijent.s, SOL_SOCKET, SO_RCVBUF,
                                  reinterpret_cast<char*>(&velicina), &duzina));
    PROVERI_JEDNAKO(4096, velicina);
    ProveriPodesavanja(klijent.s);

    // Server šalje dok kernel prima; klijent ne čita. Bez SO_RCVBUF Windows bi povećavao
    // prijemni prozor i primio višestruko više.
    char blok[1024] = {};
    uint32_t predato = 0;
    const ULONGLONG rok = GetTickCount64() + 2000;
    while (predato < 8u * 1024 * 1024 && GetTickCount64() < rok) {
        const int n = send(server.s, blok, static_cast<int>(sizeof(blok)), 0);
        if (n == SOCKET_ERROR) {
            PROVERI_JEDNAKO(WSAEWOULDBLOCK, WSAGetLastError());
            Sleep(10);  // da prozor klijenta stigne da se objavi
            const int opet = send(server.s, blok, static_cast<int>(sizeof(blok)), 0);
            if (opet == SOCKET_ERROR) {
                break;
            }
            predato += static_cast<uint32_t>(opet);
            continue;
        }
        predato += static_cast<uint32_t>(n);
    }
    PROVERI(predato > 0);
    PROVERI(predato < 1024u * 1024);  // izmereno 72 KB; bez SO_RCVBUF višestruko više
}

/// Brzo odbijanje i istek roka su dozvoljeni, čekanje na sistemski rok nije.
TEST(Soket_PoveziNaZatvorenPort)
{
    TestSoket slusa{Soket_Slusaj(0, Konst::LISTEN_RED)};
    PROVERI(slusa.s != INVALID_SOCKET);
    const AdresaIpPort adresa = {"127.0.0.1", Soket_LokalniPort(slusa.s)};
    PROVERI(adresa.port != 0);
    Soket_Zatvori(&slusa.s);

    const ULONGLONG pocetak = GetTickCount64();
    TestSoket veza{Soket_Povezi(&adresa, 500)};
    const int greska = WSAGetLastError();
    const ULONGLONG trajanje = GetTickCount64() - pocetak;
    PROVERI(veza.s == INVALID_SOCKET);
    PROVERI(greska == WSAETIMEDOUT || greska == WSAECONNREFUSED);
    PROVERI(trajanje < 800);
}

/// Neispravna IPv4 adresa se odbija pre čekanja na vezu.
TEST(Soket_PoveziNeispravnaAdresa)
{
    const AdresaIpPort adrese[] = {{"999.1.1.1", 5000}, {"abc", 5000}};
    for (const AdresaIpPort& adresa : adrese) {
        const ULONGLONG pocetak = GetTickCount64();
        TestSoket veza{Soket_Povezi(&adresa, 1000)};
        PROVERI(veza.s == INVALID_SOCKET);
        PROVERI_JEDNAKO(WSAEINVAL, WSAGetLastError());
        PROVERI(GetTickCount64() - pocetak < 200);
    }
}

/// Zatvaranje poništava vrednost soketa i bezbedno je ponoviti ga.
TEST(Soket_ZatvoriDvaput)
{
    SOCKET s = Soket_Slusaj(0, Konst::LISTEN_RED);
    PROVERI(s != INVALID_SOCKET);
    Soket_Zatvori(&s);
    PROVERI(s == INVALID_SOCKET);
    Soket_Zatvori(&s);
    PROVERI(s == INVALID_SOCKET);
}

namespace {

struct TestBudjenje {
    Budjenje b = {INVALID_SOCKET, {}};

    /// Zatvara UDP soket i pri ranom izlasku iz testa.
    ~TestBudjenje()
    {
        Budjenje_Zatvori(&b);
    }
};

struct CekanjeNaSokete {
    SOCKET udp;
    SOCKET tcp;
    HANDLE spremna = nullptr;
    HANDLE nit = nullptr;

    /// Čeka kraj niti pre zatvaranja događaja i soketa koje nit koristi.
    ~CekanjeNaSokete()
    {
        if (nit != nullptr) {
            WaitForSingleObject(nit, INFINITE);
            CloseHandle(nit);
        }
        if (spremna != nullptr) {
            CloseHandle(spremna);
        }
    }
};

/// Pomoćna nit čeka najviše pet sekundi i proverava da se probudila samo zbog UDP soketa.
DWORD WINAPI CekajBudjenje(void* parametar)
{
    const CekanjeNaSokete* c = static_cast<CekanjeNaSokete*>(parametar);
    fd_set citanje;
    FD_ZERO(&citanje);
    FD_SET(c->udp, &citanje);
    FD_SET(c->tcp, &citanje);
    timeval vreme = {5, 0};
    PROVERI_NIT(SetEvent(c->spremna) != FALSE);
    const ULONGLONG pocetak = GetTickCount64();
    const int spremno = select(0, &citanje, nullptr, nullptr, &vreme);
    PROVERI_NIT(GetTickCount64() - pocetak < 800);
    PROVERI_NIT(spremno == 1);
    PROVERI_NIT(FD_ISSET(c->udp, &citanje));
    PROVERI_NIT(!FD_ISSET(c->tcp, &citanje));
    return 0;
}

}  // namespace

/// Druga nit budi select() dok TCP veza miruje. Posle pražnjenja nema čekajućih buđenja.
TEST(Budjenje_PrekidaSelectDrugeNiti)
{
    TestSoket klijent, server;
    PROVERI(PoveziPar(&klijent, &server));
    TestBudjenje t;
    PROVERI(Budjenje_Napravi(&t.b));
    CekanjeNaSokete c{t.b.soket, server.s};
    c.spremna = CreateEvent(nullptr, TRUE, FALSE, nullptr);
    PROVERI(c.spremna != nullptr);
    c.nit = CreateThread(nullptr, 0, CekajBudjenje, &c, 0, nullptr);
    PROVERI(c.nit != nullptr);
    PROVERI_JEDNAKO(WAIT_OBJECT_0, WaitForSingleObject(c.spremna, 1000));
    PROVERI_JEDNAKO(WAIT_TIMEOUT, WaitForSingleObject(c.nit, 50));
    PROVERI(Budjenje_Posalji(&t.b));
    PROVERI_JEDNAKO(WAIT_OBJECT_0, WaitForSingleObject(c.nit, 1000));
    Budjenje_Isprazni(&t.b);
    PROVERI_JEDNAKO(0, CekajCitanje(t.b.soket, 0));
}

/// Hiljadu uzastopnih buđenja na lokalnom portu prazni se jednim pozivom.
TEST(Budjenje_MnogoSlanjaPrePraznjenja)
{
    TestBudjenje t;
    PROVERI(Budjenje_Napravi(&t.b));
    PROVERI_JEDNAKO(htonl(INADDR_LOOPBACK), t.b.adresa.sin_addr.s_addr);
    PROVERI(t.b.adresa.sin_port != 0);
    PROVERI_JEDNAKO(Soket_LokalniPort(t.b.soket), ntohs(t.b.adresa.sin_port));
    for (int i = 0; i < 1000; ++i) {
        PROVERI(Budjenje_Posalji(&t.b));
    }
    PROVERI_JEDNAKO(1, CekajCitanje(t.b.soket, 1));
    Budjenje_Isprazni(&t.b);
    PROVERI_JEDNAKO(0, CekajCitanje(t.b.soket, 0));
}

/// Ponovljeno zatvaranje ostavlja nevažeći soket za buđenje.
TEST(Budjenje_ZatvoriDvaput)
{
    Budjenje b;
    PROVERI(Budjenje_Napravi(&b));
    Budjenje_Zatvori(&b);
    PROVERI(b.soket == INVALID_SOCKET);
    Budjenje_Zatvori(&b);
    PROVERI(b.soket == INVALID_SOCKET);
}
