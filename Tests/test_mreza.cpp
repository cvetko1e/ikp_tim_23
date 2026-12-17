/**
 * @file test_mreza.cpp
 * Testovi prijema (K7): poruka u delovima i više poruka u jednom slanju, vreme prijema,
 * DISCONNECT, PARENT_UP pre prve poruke i PARENT_DOWN, prekid pre preuzimanja veze i zahtev
 * za čitanje svih veza (K8, Mreza_ProbudiIo), neispravan format, zatvoren ulazni
 * red, gašenje sa aktivnim vezama i 100 aktivnih veza uz privremenu obradu.
 * Klijente glumi sam test preko Soket_Povezi na 127.0.0.1.
 */

#include "mreza.h"
#include "protokol.h"
#include "test_okvir.h"

#include <string.h>

namespace {

constexpr DWORD CEKANJE_MS = 2000;  ///< koliko test čeka jednu poruku iz ulaznog reda

/// Soket koji se zatvara pri izlasku iz testa, i kada PROVERI prekine test ranije.
struct Soket {
    SOCKET s;
    explicit Soket(SOCKET soket = INVALID_SOCKET) : s(soket) {}
    ~Soket() { Soket_Zatvori(&s); }
    Soket(const Soket&) = delete;
    Soket& operator=(const Soket&) = delete;
};

/// Ulazni red i prijem jednog testa. Destruktor gasi prijem, a pre oslobađanja reda zatvara
/// sokete iz preostalih DISCONNECT i PARENT_DOWN događaja, kao T_send na ZATVORI.
struct Okruzenje {
    Red      ulaz;
    Mreza    mreza;
    uint16_t port;
    bool     red_ok;
    bool     ok;

    explicit Okruzenje(bool sa_prijemom) : port(0), red_ok(false), ok(false)
    {
        memset(&ulaz, 0, sizeof(ulaz));
        memset(&mreza, 0, sizeof(mreza));
        red_ok = Red_Inicijalizuj(&ulaz, 64, 8192);
        if (!red_ok) {
            return;
        }
        SOCKET slusa = INVALID_SOCKET;
        if (sa_prijemom) {
            slusa = Soket_Slusaj(0, Konst::LISTEN_RED);
            port = Soket_LokalniPort(slusa);
            if (slusa == INVALID_SOCKET || port == 0) {
                Soket_Zatvori(&slusa);
                return;
            }
        }
        ok = Mreza_Pokreni(&mreza, &ulaz, slusa);
        if (!ok) {
            Soket_Zatvori(&slusa);
        }
    }

    ~Okruzenje()
    {
        Mreza_Oslobodi(&mreza);
        if (red_ok) {
            Red_Zatvori(&ulaz);
            Poruka p;
            while (Red_Uzmi(&ulaz, &p, 0) == IshodReda::Preuzeto) {
                if (p.tip == TipPoruke::DISCONNECT || p.tip == TipPoruke::PARENT_DOWN) {
                    Soket_Zatvori(&p.veza.soket);
                }
            }
            Red_Oslobodi(&ulaz);
        }
    }

    Okruzenje(const Okruzenje&) = delete;
    Okruzenje& operator=(const Okruzenje&) = delete;
};

/// Povezuje se na 127.0.0.1:port.
SOCKET Povezi(uint16_t port, uint32_t timeout_ms = 1000)
{
    AdresaIpPort a;
    memset(&a, 0, sizeof(a));
    memcpy(a.ip, "127.0.0.1", 10);
    a.port = port;
    return Soket_Povezi(&a, timeout_ms);
}

/// Prihvata jednu vezu na neblokirajućem slušajućem soketu, čeka najviše `ms`.
SOCKET Prihvati(SOCKET slusa, uint32_t ms)
{
    const ULONGLONG rok = GetTickCount64() + ms;
    for (;;) {
        const SOCKET s = Soket_Prihvati(slusa);
        if (s != INVALID_SOCKET || GetTickCount64() >= rok) {
            return s;
        }
        Sleep(1);
    }
}

/// Šalje ceo niz bajtova na neblokirajući soket.
bool PosaljiSve(SOCKET s, const uint8_t* buf, int n)
{
    const ULONGLONG rok = GetTickCount64() + 2000;
    int poslato = 0;
    while (poslato < n) {
        const int r = send(s, reinterpret_cast<const char*>(buf + poslato), n - poslato, 0);
        if (r > 0) {
            poslato += r;
            continue;
        }
        if (r == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK &&
            GetTickCount64() < rok) {
            Sleep(1);
            continue;
        }
        return false;
    }
    return true;
}

/// Serijalizuje i šalje jednu poruku.
bool PosaljiPoruku(SOCKET s, const Poruka& p)
{
    uint8_t buf[MAX_PORUKA_B];
    const int n = Protokol_Serijalizuj(&p, buf, MAX_PORUKA_B);
    return n > 0 && PosaljiSve(s, buf, n);
}

Poruka Registracija(uint32_t id)
{
    Poruka p = Poruka_Napravi(TipPoruke::REGISTER);
    p.telo.reg.tip_klijenta = Uloga::UREDJAJ;
    p.telo.reg.id = id;
    p.telo.reg.budzet = 0;
    return p;
}

Poruka Zahtev(uint32_t req_id, SnagaW snaga)
{
    Poruka p = Poruka_Napravi(TipPoruke::POWER_REQ);
    p.telo.req.req_id = req_id;
    p.telo.req.snaga = snaga;
    p.telo.req.rok_ms = Konst::ROK_UREDJAJA_MS;
    return p;
}

/// Sledeća poruka iz ulaznog reda, uz čekanje najviše CEKANJE_MS.
bool Uzmi(Red* ulaz, Poruka* p)
{
    return Red_Uzmi(ulaz, p, CEKANJE_MS) == IshodReda::Preuzeto;
}

bool IstaVeza(const IdVeze& a, const IdVeze& b)
{
    return a.soket == b.soket && a.broj == b.broj;
}

/// Da li je soket i dalje otvoren sa obe strane: recv nema podataka, a nije ni kraj veze.
bool JeOtvoren(SOCKET s)
{
    char b = 0;
    const int r = recv(s, &b, 1, 0);
    return r == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK;
}

/// Čeka da druga strana zatvori vezu (recv vrati 0 ili grešku), najviše `ms`.
bool CekajZatvaranje(SOCKET s, uint32_t ms)
{
    const ULONGLONG rok = GetTickCount64() + ms;
    for (;;) {
        fd_set citanje;
        FD_ZERO(&citanje);
        FD_SET(s, &citanje);
        timeval tv;
        tv.tv_sec = 0;
        tv.tv_usec = 20 * 1000;
        if (select(0, &citanje, nullptr, nullptr, &tv) > 0) {
            char b[64];
            const int r = recv(s, b, static_cast<int>(sizeof(b)), 0);
            if (r == 0 || (r == SOCKET_ERROR && WSAGetLastError() != WSAEWOULDBLOCK)) {
                return true;
            }
        }
        if (GetTickCount64() >= rok) {
            return false;
        }
    }
}

/// Da li je događaj prekid veze, posle kog soket pripada „T_send-u“, tj. testu.
bool JePrekid(const Poruka& p)
{
    return p.tip == TipPoruke::DISCONNECT || p.tip == TipPoruke::PARENT_DOWN;
}

/// Čeka da broj aktivnih veza i prijavljenih prekida dostigne zadate vrednosti, najviše `ms`.
/// T_io menja brojače posle objave prekida, pa ih test ne čita odmah po preuzimanju događaja.
bool CekajBrojace(Mreza* m, uint32_t aktivnih, uint64_t prekida, uint32_t ms)
{
    const ULONGLONG rok = GetTickCount64() + ms;
    MrezaBrojaci b;
    for (;;) {
        Mreza_Brojaci(m, &b);
        if (b.aktivnih_veza == aktivnih && b.prekida == prekida) {
            return true;
        }
        if (GetTickCount64() >= rok) {
            return false;
        }
        Sleep(5);
    }
}

/// Čeka da `n` T_io niti primeti zatvoren ulazni red, najviše `ms`.
bool CekajNitiBezUlaza(Mreza* m, uint32_t n, uint32_t ms)
{
    const ULONGLONG rok = GetTickCount64() + ms;
    MrezaBrojaci b;
    for (;;) {
        Mreza_Brojaci(m, &b);
        if (b.niti_bez_ulaza == n) {
            return true;
        }
        if (GetTickCount64() >= rok) {
            return false;
        }
        Sleep(5);
    }
}

/// Čeka da brojač primljenih poruka dostigne `n`, najviše `ms`.
bool CekajPrimljeno(Mreza* m, uint64_t n, uint32_t ms)
{
    const ULONGLONG rok = GetTickCount64() + ms;
    MrezaBrojaci b;
    for (;;) {
        Mreza_Brojaci(m, &b);
        if (b.primljeno >= n) {
            return true;
        }
        if (GetTickCount64() >= rok) {
            return false;
        }
        Sleep(5);
    }
}

}  // namespace

TEST(Mreza_PokretanjeBezRedaNeuspeva)
{
    Mreza m;
    memset(&m, 0, sizeof(m));
    PROVERI(!Mreza_Pokreni(&m, nullptr, INVALID_SOCKET));
    Mreza_Oslobodi(&m);
    Mreza_Oslobodi(&m);
}

TEST(Mreza_BrojVezePreskaceNulu)
{
    Mreza m;
    memset(&m, 0, sizeof(m));
    m.sledeci_broj = -1;  // sledeće povećanje daje 0, koje znači „nema veze“
    const IdVeze id = Mreza_NoviId(&m, INVALID_SOCKET);
    PROVERI_JEDNAKO(1, id.broj);
    PROVERI(id.soket == INVALID_SOCKET);
    PROVERI_JEDNAKO(2, Mreza_NoviId(&m, INVALID_SOCKET).broj);
}

TEST(Mreza_PorukaUDelovimaIDveUJednomSlanju)
{
    Okruzenje o(true);
    PROVERI(o.ok);
    Soket c(Povezi(o.port));
    PROVERI(c.s != INVALID_SOCKET);

    uint8_t reg[MAX_PORUKA_B];
    uint8_t req[MAX_PORUKA_B];
    const Poruka registracija = Registracija(1000);
    const Poruka zahtev = Zahtev(7, 1500);
    const int n_reg = Protokol_Serijalizuj(&registracija, reg, MAX_PORUKA_B);
    const int n_req = Protokol_Serijalizuj(&zahtev, req, MAX_PORUKA_B);
    PROVERI_JEDNAKO(ZAGLAVLJE_B + TELO_REGISTER_B, n_reg);
    PROVERI_JEDNAKO(ZAGLAVLJE_B + TELO_POWER_REQ_B, n_req);

    // Prva 3 bajta zaglavlja: to još nije poruka.
    PROVERI(PosaljiSve(c.s, reg, 3));
    Sleep(50);
    Poruka p;
    PROVERI(Red_Uzmi(&o.ulaz, &p, 0) == IshodReda::Isteklo);

    // Ostatak prve poruke i cela druga u jednom send().
    uint8_t ostatak[2 * MAX_PORUKA_B];
    memcpy(ostatak, reg + 3, static_cast<size_t>(n_reg - 3));
    memcpy(ostatak + (n_reg - 3), req, static_cast<size_t>(n_req));
    const ULONGLONG pre_slanja = GetTickCount64();
    PROVERI(PosaljiSve(c.s, ostatak, n_reg - 3 + n_req));

    PROVERI(Uzmi(&o.ulaz, &p));
    PROVERI(p.tip == TipPoruke::REGISTER);
    PROVERI_JEDNAKO(1000, p.telo.reg.id);
    PROVERI(p.veza.soket != INVALID_SOCKET);
    PROVERI_JEDNAKO(1, p.veza.broj);
    PROVERI(p.vreme_prijema_ms >= pre_slanja);
    PROVERI(p.vreme_prijema_ms <= GetTickCount64());
    const IdVeze veza = p.veza;

    PROVERI(Uzmi(&o.ulaz, &p));
    PROVERI(p.tip == TipPoruke::POWER_REQ);
    PROVERI_JEDNAKO(7, p.telo.req.req_id);
    PROVERI_JEDNAKO(1500, p.telo.req.snaga);
    PROVERI(IstaVeza(veza, p.veza));

    // Klijent zatvara vezu: DISCONNECT sa istim identitetom, soket ostaje otvoren za T_send.
    Soket_Zatvori(&c.s);
    PROVERI(Uzmi(&o.ulaz, &p));
    const Soket predat(JePrekid(p) ? p.veza.soket : INVALID_SOCKET);  // T_send na ZATVORI
    PROVERI(p.tip == TipPoruke::DISCONNECT);
    PROVERI(IstaVeza(veza, p.veza));

    PROVERI(CekajBrojace(&o.mreza, 0, 1, 1000));
    MrezaBrojaci b;
    Mreza_Brojaci(&o.mreza, &b);
    PROVERI_JEDNAKO(1, b.niti_io);
    PROVERI_JEDNAKO(0, b.aktivnih_veza);
    PROVERI_JEDNAKO(1, b.prihvaceno);
    PROVERI_JEDNAKO(2, b.primljeno);
    PROVERI_JEDNAKO(1, b.prekida);
    PROVERI_JEDNAKO(0, b.gresaka_formata);
}

TEST(Mreza_RoditeljskaVezaParentUpPrePrvePoruke)
{
    Okruzenje o(false);  // bez T_accept: vezu predaje test, kao T_roditelj
    PROVERI(o.ok);
    Soket slusa(Soket_Slusaj(0, Konst::LISTEN_RED));
    PROVERI(slusa.s != INVALID_SOCKET);
    Soket dete(Povezi(Soket_LokalniPort(slusa.s)));
    PROVERI(dete.s != INVALID_SOCKET);
    Soket roditelj(Prihvati(slusa.s, 1000));
    PROVERI(roditelj.s != INVALID_SOCKET);

    // Roditelj odgovori pre nego što T_io preuzme vezu: bajtovi već čekaju na soketu.
    Poruka ack = Poruka_Napravi(TipPoruke::REGISTER_ACK);
    ack.telo.ack.status = StatusRegistracije::PRIHVACEN;
    ack.telo.ack.parent_id = 0;
    PROVERI(PosaljiPoruku(roditelj.s, ack));
    Sleep(20);

    const IdVeze id = Mreza_NoviId(&o.mreza, dete.s);
    PROVERI(Mreza_PredajVezu(&o.mreza, &id, true));
    dete.s = INVALID_SOCKET;  // soket sada pripada mreži, pa preko ZATVORI T_send-u

    Poruka p;
    PROVERI(Uzmi(&o.ulaz, &p));
    PROVERI(p.tip == TipPoruke::PARENT_UP);
    PROVERI(IstaVeza(id, p.veza));
    PROVERI(Uzmi(&o.ulaz, &p));
    PROVERI(p.tip == TipPoruke::REGISTER_ACK);
    PROVERI(IstaVeza(id, p.veza));

    Soket_Zatvori(&roditelj.s);
    PROVERI(Uzmi(&o.ulaz, &p));
    const Soket predat(JePrekid(p) ? p.veza.soket : INVALID_SOCKET);
    PROVERI(p.tip == TipPoruke::PARENT_DOWN);
    PROVERI(IstaVeza(id, p.veza));
}

TEST(Mreza_VezaPrekinutaPrePreuzimanja)
{
    // T_send može da prekine vezu ka roditelju (shutdown) dok ona još čeka u redu novih veza,
    // npr. ako slanje REGISTER-a ne uspe. Lokalni shutdown() ne budi select(), pa T_io mora
    // da proba recv() odmah pri preuzimanju.
    Okruzenje o(false);
    PROVERI(o.ok);
    Soket slusa(Soket_Slusaj(0, Konst::LISTEN_RED));
    PROVERI(slusa.s != INVALID_SOCKET);
    Soket dete(Povezi(Soket_LokalniPort(slusa.s)));
    PROVERI(dete.s != INVALID_SOCKET);
    Soket roditelj(Prihvati(slusa.s, 1000));
    PROVERI(roditelj.s != INVALID_SOCKET);

    PROVERI(shutdown(dete.s, SD_BOTH) == 0);
    const IdVeze id = Mreza_NoviId(&o.mreza, dete.s);
    PROVERI(Mreza_PredajVezu(&o.mreza, &id, true));
    dete.s = INVALID_SOCKET;  // soket sada pripada mreži, pa preko ZATVORI T_send-u

    Poruka p;
    PROVERI(Uzmi(&o.ulaz, &p));
    PROVERI(p.tip == TipPoruke::PARENT_UP);
    const ULONGLONG pocetak = GetTickCount64();
    PROVERI(Uzmi(&o.ulaz, &p));
    const Soket predat(JePrekid(p) ? p.veza.soket : INVALID_SOCKET);
    PROVERI(p.tip == TipPoruke::PARENT_DOWN);
    PROVERI(IstaVeza(id, p.veza));
    PROVERI(GetTickCount64() - pocetak < Konst::SELECT_TIMEOUT_MS);  // bez buđenja i isteka
}

TEST(Mreza_ZahtevZaCitanjeBezUdpBudjenja)
{
    // Mreza_ProbudiIo pamti zahtev u zastavici, pa prekid stiže i kada UDP buđenje ne stigne:
    // ovde se postavlja samo zastavica, a nit je vidi posle isteka select()-a.
    Okruzenje o(true);
    PROVERI(o.ok);
    Soket c(Povezi(o.port));
    PROVERI(c.s != INVALID_SOCKET);
    PROVERI(PosaljiPoruku(c.s, Registracija(1000)));
    Poruka p;
    PROVERI(Uzmi(&o.ulaz, &p));
    PROVERI(p.tip == TipPoruke::REGISTER);
    const IdVeze id = p.veza;

    PROVERI(shutdown(id.soket, SD_BOTH) == 0);  // kao T_send za sporu vezu
    Sleep(2 * Konst::SELECT_TIMEOUT_MS);
    PROVERI_JEDNAKO(0, Red_Broj(&o.ulaz));  // bez zahteva T_io ne primećuje prekid

    EnterCriticalSection(&o.mreza.cs);
    const uint32_t niti = o.mreza.broj_niti;
    if (niti == 1) {
        InterlockedExchange(&o.mreza.niti[0]->citaj_sve, 1);
    }
    LeaveCriticalSection(&o.mreza.cs);
    PROVERI_JEDNAKO(1, niti);
    PROVERI(Uzmi(&o.ulaz, &p));
    const Soket predat(JePrekid(p) ? p.veza.soket : INVALID_SOCKET);
    PROVERI(p.tip == TipPoruke::DISCONNECT);
    PROVERI(IstaVeza(id, p.veza));
}

TEST(Mreza_NeispravanFormatPrekidaVezu)
{
    Okruzenje o(true);
    PROVERI(o.ok);
    Soket c(Povezi(o.port));
    PROVERI(c.s != INVALID_SOCKET);

    PROVERI(PosaljiPoruku(c.s, Registracija(1001)));
    const uint8_t los[4] = {0x00, 0x63, 0x00, 0x00};  // tip 99 ne postoji
    PROVERI(PosaljiSve(c.s, los, 4));

    Poruka p;
    PROVERI(Uzmi(&o.ulaz, &p));
    PROVERI(p.tip == TipPoruke::REGISTER);
    const IdVeze veza = p.veza;
    PROVERI(Uzmi(&o.ulaz, &p));
    const Soket predat(JePrekid(p) ? p.veza.soket : INVALID_SOCKET);
    PROVERI(p.tip == TipPoruke::DISCONNECT);
    PROVERI(IstaVeza(veza, p.veza));

    PROVERI(CekajBrojace(&o.mreza, 0, 1, 1000));
    MrezaBrojaci b;
    Mreza_Brojaci(&o.mreza, &b);
    PROVERI_JEDNAKO(1, b.gresaka_formata);
}

TEST(Mreza_ZatvorenUlazniRedZadrzavaSokete)
{
    Okruzenje o(true);
    PROVERI(o.ok);
    Soket c(Povezi(o.port));
    PROVERI(c.s != INVALID_SOCKET);
    PROVERI(PosaljiPoruku(c.s, Registracija(1002)));
    Poruka p;
    PROVERI(Uzmi(&o.ulaz, &p));
    PROVERI(p.tip == TipPoruke::REGISTER);

    // Korak 2 gašenja: SHUTDOWN je poslednji, red je zatvoren za upis.
    PROVERI(Red_ZavrsiUlaz(&o.ulaz));
    PROVERI(PosaljiPoruku(c.s, Zahtev(1, 100)));  // budi T_io, koja vidi zatvoren red
    PROVERI(CekajNitiBezUlaza(&o.mreza, 1, 1000));
    PROVERI(JeOtvoren(c.s));  // T_io ne zatvara aktivan soket dok čeka zaustavljanje

    PROVERI(Uzmi(&o.ulaz, &p));
    PROVERI(p.tip == TipPoruke::SHUTDOWN);
    PROVERI(Red_Uzmi(&o.ulaz, &p, 0) == IshodReda::Zatvoreno);

    // Korak 4: posle buđenja T_io zatvara svoje sokete i izlazi.
    Mreza_ZaustaviPrijem(&o.mreza);
    const ULONGLONG pre = GetTickCount64();
    Mreza_ZaustaviIo(&o.mreza);
    PROVERI(GetTickCount64() - pre < 1000);
    PROVERI(CekajZatvaranje(c.s, 1000));

    MrezaBrojaci b;
    Mreza_Brojaci(&o.mreza, &b);
    PROVERI_JEDNAKO(0, b.aktivnih_veza);
    PROVERI_JEDNAKO(0, b.prekida);
}

TEST(Mreza_GasenjeSaAktivnimVezama)
{
    Okruzenje o(true);
    PROVERI(o.ok);
    Soket c[3];
    for (uint32_t i = 0; i < 3; ++i) {
        c[i].s = Povezi(o.port);
        PROVERI(c[i].s != INVALID_SOCKET);
        PROVERI(PosaljiPoruku(c[i].s, Registracija(2000 + i)));
    }
    Poruka p;
    for (uint32_t i = 0; i < 3; ++i) {
        PROVERI(Uzmi(&o.ulaz, &p));
        PROVERI(p.tip == TipPoruke::REGISTER);
    }

    // Korak 1: posle zaustavljanja prijema nove veze ne prolaze.
    Mreza_ZaustaviPrijem(&o.mreza);
    Soket kasni(Povezi(o.port, 300));
    PROVERI(kasni.s == INVALID_SOCKET);

    // Korak 4: T_io zatvara aktivne sokete brzo, bez čekanja klijenata.
    const ULONGLONG pre = GetTickCount64();
    Mreza_ZaustaviIo(&o.mreza);
    PROVERI(GetTickCount64() - pre < 1000);
    for (uint32_t i = 0; i < 3; ++i) {
        PROVERI(CekajZatvaranje(c[i].s, 1000));
    }

    // Posle zaustavljanja nova veza se ne predaje; soket ostaje pozivaocu.
    Soket slusa(Soket_Slusaj(0, Konst::LISTEN_RED));
    Soket jos(Povezi(Soket_LokalniPort(slusa.s)));
    PROVERI(jos.s != INVALID_SOCKET);
    const IdVeze id = Mreza_NoviId(&o.mreza, jos.s);
    PROVERI(!Mreza_PredajVezu(&o.mreza, &id, false));

    MrezaBrojaci b;
    Mreza_Brojaci(&o.mreza, &b);
    PROVERI_JEDNAKO(0, b.aktivnih_veza);
    PROVERI_JEDNAKO(1, b.odbijeno);
}

namespace {

constexpr uint32_t STO_KLIJENATA = 100;
constexpr uint32_t ZAHTEVA_PO_KLIJENTU = 20;
constexpr uint32_t PRVI_ID = 1000;
constexpr uint32_t MAX_BROJ_VEZE = 256;

/// Privremena obrada (umesto T_obrada iz A4): proverava redosled po vezi i na DISCONNECT
/// zatvara soket, kao T_send na ZATVORI.
struct PrivremenaObrada {
    Red*          ulaz;
    HANDLE        nit;
    uint32_t      klijent[MAX_BROJ_VEZE];   ///< veza.broj -> id iz REGISTER
    uint32_t      poslednji[MAX_BROJ_VEZE]; ///< veza.broj -> poslednji req_id
    bool          vidjen[STO_KLIJENATA];
    volatile LONG registracija;
    volatile LONG zahteva;
    volatile LONG prekida;
    volatile LONG gresaka;

    explicit PrivremenaObrada(Red* red)
        : ulaz(red), nit(nullptr), registracija(0), zahteva(0), prekida(0), gresaka(0)
    {
        memset(klijent, 0, sizeof(klijent));
        memset(poslednji, 0, sizeof(poslednji));
        memset(vidjen, 0, sizeof(vidjen));
    }

    /// Zatvara red, pa nit izlazi i kada je test pao pre nego što su stigli svi prekidi.
    ~PrivremenaObrada()
    {
        if (nit != nullptr) {
            Red_Zatvori(ulaz);
            WaitForSingleObject(nit, INFINITE);
            CloseHandle(nit);
        }
    }

    PrivremenaObrada(const PrivremenaObrada&) = delete;
    PrivremenaObrada& operator=(const PrivremenaObrada&) = delete;

    void Obradi(Poruka* p)
    {
        const uint32_t b = p->veza.broj;
        if (b == 0 || b >= MAX_BROJ_VEZE) {
            InterlockedIncrement(&gresaka);
            return;
        }
        switch (p->tip) {
        case TipPoruke::REGISTER: {
            const uint32_t id = p->telo.reg.id;
            if (klijent[b] != 0 || id < PRVI_ID || id >= PRVI_ID + STO_KLIJENATA ||
                vidjen[id - PRVI_ID]) {
                InterlockedIncrement(&gresaka);
                return;
            }
            vidjen[id - PRVI_ID] = true;
            klijent[b] = id;
            InterlockedIncrement(&registracija);
            return;
        }
        case TipPoruke::POWER_REQ:
            if (klijent[b] == 0 || p->telo.req.req_id != poslednji[b] + 1) {
                InterlockedIncrement(&gresaka);
            }
            poslednji[b] = p->telo.req.req_id;
            InterlockedIncrement(&zahteva);
            return;
        case TipPoruke::DISCONNECT:
            if (poslednji[b] != ZAHTEVA_PO_KLIJENTU) {
                InterlockedIncrement(&gresaka);
            }
            Soket_Zatvori(&p->veza.soket);
            InterlockedIncrement(&prekida);
            return;
        default:
            InterlockedIncrement(&gresaka);
            return;
        }
    }

    static DWORD WINAPI Petlja(LPVOID arg)
    {
        PrivremenaObrada* o = static_cast<PrivremenaObrada*>(arg);
        while (InterlockedCompareExchange(&o->prekida, 0, 0) <
               static_cast<LONG>(STO_KLIJENATA)) {
            Poruka p;
            if (Red_Uzmi(o->ulaz, &p, 10000) != IshodReda::Preuzeto) {
                break;
            }
            o->Obradi(&p);
        }
        return 0;
    }
};

}  // namespace

TEST(Mreza_StoVezaPrivremenaObrada)
{
    Okruzenje o(true);
    PROVERI(o.ok);
    PrivremenaObrada obrada(&o.ulaz);
    obrada.nit = CreateThread(nullptr, 0, PrivremenaObrada::Petlja, &obrada, 0, nullptr);
    PROVERI(obrada.nit != nullptr);

    Soket klijenti[STO_KLIJENATA];
    for (uint32_t i = 0; i < STO_KLIJENATA; ++i) {
        klijenti[i].s = Povezi(o.port);
        PROVERI(klijenti[i].s != INVALID_SOCKET);
    }
    // Svi klijenti šalju naizmenično: prvo REGISTER, pa po jedan zahtev u svakom krugu.
    for (uint32_t i = 0; i < STO_KLIJENATA; ++i) {
        PROVERI(PosaljiPoruku(klijenti[i].s, Registracija(PRVI_ID + i)));
    }
    for (uint32_t krug = 1; krug <= ZAHTEVA_PO_KLIJENTU; ++krug) {
        for (uint32_t i = 0; i < STO_KLIJENATA; ++i) {
            PROVERI(PosaljiPoruku(klijenti[i].s, Zahtev(krug, 100 + i)));
        }
    }

    const uint64_t ukupno = STO_KLIJENATA * (1 + ZAHTEVA_PO_KLIJENTU);
    PROVERI(CekajPrimljeno(&o.mreza, ukupno, 5000));
    MrezaBrojaci b;
    Mreza_Brojaci(&o.mreza, &b);
    PROVERI_JEDNAKO(2, b.niti_io);  // 100 veza = 63 + 37
    PROVERI_JEDNAKO(STO_KLIJENATA, b.aktivnih_veza);
    PROVERI_JEDNAKO(STO_KLIJENATA, b.prihvaceno);

    for (uint32_t i = 0; i < STO_KLIJENATA; ++i) {
        Soket_Zatvori(&klijenti[i].s);
    }
    PROVERI(WaitForSingleObject(obrada.nit, 5000) == WAIT_OBJECT_0);

    PROVERI_JEDNAKO(0, obrada.gresaka);
    PROVERI_JEDNAKO(STO_KLIJENATA, obrada.registracija);
    PROVERI_JEDNAKO(STO_KLIJENATA * ZAHTEVA_PO_KLIJENTU, obrada.zahteva);
    PROVERI_JEDNAKO(STO_KLIJENATA, obrada.prekida);
    PROVERI(CekajBrojace(&o.mreza, 0, STO_KLIJENATA, 2000));
    Mreza_Brojaci(&o.mreza, &b);
    PROVERI_JEDNAKO(0, b.gresaka_formata);
    PROVERI_JEDNAKO(0, b.odbijeno);
    PROVERI_JEDNAKO(0, b.nema_memorije);
}
