/**
 * @file test_izvor.cpp
 * Testovi niti Izvora (A6) preko pravih soketa na 127.0.0.1. Koren glumi sam test.
 */

#include "izvor.h"
#include "konstante.h"
#include "protokol.h"
#include "test_okvir.h"

#include <process.h>
#include <stdio.h>
#include <string.h>

namespace {

constexpr uint32_t CEKANJE_MS = 2000;  ///< koliko test čeka odgovor koji mora da stigne

/// Poslednji prikaz koji je T_ispis poslala.
struct Prikaz {
    CRITICAL_SECTION cs;
    char             tekst[2048];
    uint32_t         broj;
};

void SacuvajPrikaz(const char* tekst, void* kontekst)
{
    Prikaz* p = static_cast<Prikaz*>(kontekst);
    EnterCriticalSection(&p->cs);
    snprintf(p->tekst, sizeof(p->tekst), "%s", tekst);
    ++p->broj;
    LeaveCriticalSection(&p->cs);
}

/// Izvor u radu, sa 100 kW. Gasi se i kada PROVERI prekine test.
struct ProbniIzvor {
    Izvor  izvor;
    Prikaz prikaz;
    char   greska[256];
    bool   ok;

    explicit ProbniIzvor(uint32_t kasnjenje_ms = 0)
    {
        InitializeCriticalSection(&prikaz.cs);
        prikaz.tekst[0] = '\0';
        prikaz.broj = 0;
        const IzvorPodesavanja pod = {0, 100000, kasnjenje_ms, 20, SacuvajPrikaz, &prikaz};
        ok = Izvor_Pokreni(&izvor, &pod, greska, sizeof(greska));
    }
    ~ProbniIzvor()
    {
        Izvor_Zaustavi(&izvor);
        DeleteCriticalSection(&prikaz.cs);
    }
    ProbniIzvor(const ProbniIzvor&) = delete;
    ProbniIzvor& operator=(const ProbniIzvor&) = delete;

    /// Čeka prikaz koji sadrži dati tekst.
    bool Prikazuje(const char* trazeno)
    {
        const ULONGLONG rok = GetTickCount64() + CEKANJE_MS;
        for (;;) {
            EnterCriticalSection(&prikaz.cs);
            const bool ima = strstr(prikaz.tekst, trazeno) != nullptr;
            LeaveCriticalSection(&prikaz.cs);
            if (ima || GetTickCount64() >= rok) {
                return ima;
            }
            Sleep(5);
        }
    }
};

/// Šta je klijent dobio dok je čekao poruku.
enum class Prijem { PORUKA, ISTEKLO, ZATVORENO };

/// Povezuje se sa malim prijemnim baferom. On mora da se podesi pre povezivanja, jer se tada
/// drugoj strani javlja koliko sme da pošalje.
SOCKET PoveziSaMalimPrijemom(uint16_t port)
{
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    const int mali = 1024;
    sockaddr_in adresa = {};
    adresa.sin_family = AF_INET;
    adresa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    adresa.sin_port = htons(port);
    if (setsockopt(s, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&mali),
                   sizeof(mali)) != 0 ||
        connect(s, reinterpret_cast<const sockaddr*>(&adresa), sizeof(adresa)) != 0 ||
        !Soket_Neblokirajuci(s)) {
        Soket_Zatvori(&s);
    }
    return s;
}

/// Klijent koji glumi koren.
struct Klijent {
    SOCKET      s;
    KruzniBafer rx;

    explicit Klijent(uint16_t port, bool mali_prijem = false) : s(INVALID_SOCKET)
    {
        KruzniBafer_Inicijalizuj(&rx, 4096);
        const AdresaIpPort adresa = {"127.0.0.1", port};
        s = mali_prijem ? PoveziSaMalimPrijemom(port) : Soket_Povezi(&adresa, 1000);
    }
    ~Klijent()
    {
        Zatvori();
        KruzniBafer_Oslobodi(&rx);
    }
    Klijent(const Klijent&) = delete;
    Klijent& operator=(const Klijent&) = delete;

    void Zatvori() { Soket_Zatvori(&s); }

    bool PosaljiBajtove(const uint8_t* b, int n)
    {
        const ULONGLONG rok = GetTickCount64() + CEKANJE_MS;
        while (n > 0) {
            const int r = send(s, reinterpret_cast<const char*>(b), n, 0);
            if (r > 0) {
                b += r;
                n -= r;
            } else if (WSAGetLastError() != WSAEWOULDBLOCK || GetTickCount64() >= rok) {
                return false;
            } else {
                Sleep(1);
            }
        }
        return true;
    }
    bool Posalji(const Poruka& p)
    {
        uint8_t b[MAX_PORUKA_B];
        const int n = Protokol_Serijalizuj(&p, b, MAX_PORUKA_B);
        return n > 0 && PosaljiBajtove(b, n);
    }
    bool PosaljiRegister(uint32_t id, Uloga uloga = Uloga::AGREGATOR)
    {
        Poruka p = Poruka_Napravi(TipPoruke::REGISTER);
        p.telo.reg.tip_klijenta = uloga;
        p.telo.reg.id = id;
        return Posalji(p);
    }
    bool Trazi(uint32_t req_id, SnagaW snaga)
    {
        Poruka p = Poruka_Napravi(TipPoruke::POWER_REQ);
        p.telo.req = {req_id, snaga, 5000};
        return Posalji(p);
    }
    bool Vrati(SnagaW snaga)
    {
        Poruka p = Poruka_Napravi(TipPoruke::RELEASE);
        p.telo.rel = {0, snaga};
        return Posalji(p);
    }
    bool PosaljiStatus(uint32_t id, uint32_t parent_id)
    {
        Poruka p = Poruka_Napravi(TipPoruke::STATUS);
        p.telo.status.id = id;
        p.telo.status.parent_id = parent_id;
        return Posalji(p);
    }

    /// Čeka sledeću poruku najviše `ms`.
    Prijem Primi(Poruka* p, uint32_t ms = CEKANJE_MS)
    {
        const ULONGLONG rok = GetTickCount64() + ms;
        for (;;) {
            if (Protokol_Izvuci(&rx, p) == 1) {
                return Prijem::PORUKA;
            }
            uint32_t slobodno = 0;
            uint8_t* deo = KruzniBafer_SlobodanDeo(&rx, &slobodno);
            const int r = recv(s, reinterpret_cast<char*>(deo), static_cast<int>(slobodno), 0);
            if (r > 0) {
                KruzniBafer_PotvrdiUpis(&rx, static_cast<uint32_t>(r));
            } else if (r == 0 || WSAGetLastError() != WSAEWOULDBLOCK) {
                return Prijem::ZATVORENO;
            } else if (GetTickCount64() >= rok) {
                return Prijem::ISTEKLO;
            } else {
                fd_set citanje;
                FD_ZERO(&citanje);
                FD_SET(s, &citanje);
                const timeval tv = {0, 10000};
                select(0, &citanje, nullptr, nullptr, &tv);
            }
        }
    }
    /// Registruje se i proverava da li je prihvaćen.
    bool Registruj(uint32_t id)
    {
        Poruka p;
        return PosaljiRegister(id) && Primi(&p) == Prijem::PORUKA &&
               p.tip == TipPoruke::REGISTER_ACK &&
               p.telo.ack.status == StatusRegistracije::PRIHVACEN &&
               p.telo.ack.parent_id == Konst::ID_IZVORA;
    }
    /// Da li je sledeća poruka odgovor na `req_id` sa datim iznosom (0 = odbijeno).
    bool Odgovor(uint32_t req_id, SnagaW snaga)
    {
        Poruka p;
        return Primi(&p) == Prijem::PORUKA && p.tip == TipPoruke::POWER_RESP &&
               p.telo.resp.req_id == req_id && p.telo.resp.snaga == snaga &&
               p.telo.resp.odobreno == (snaga > 0 ? 1 : 0);
    }
    /// Da li je Izvor zatvorio vezu bez ijedne nove poruke.
    bool Prekinut(uint32_t ms = CEKANJE_MS)
    {
        Poruka p;
        return Primi(&p, ms) == Prijem::ZATVORENO;
    }
};

}  // namespace

/// Registracija, odobravanje, odbijanje i vraćanje snage preko soketa.
TEST(Izvor_OdobravaKorenu)
{
    ProbniIzvor i;
    PROVERI(i.ok);
    Klijent k(i.izvor.port);
    PROVERI(k.Registruj(1));
    PROVERI(k.Trazi(1, 60000) && k.Odgovor(1, 60000));
    PROVERI(k.Trazi(2, 50000) && k.Odgovor(2, 0));
    PROVERI(k.Vrati(20000) && k.Trazi(3, 50000) && k.Odgovor(3, 50000));
    PROVERI(i.Prikazuje("dodeljeno=90.000 karantin=0.000 slobodno=10.000 kW, koren: agregator 1"));
}

/// REGISTER i zahtev stižu bajt po bajt, a zatim 500 zahteva u jednom slanju.
TEST(Izvor_PorukeUDelovimaIZajedno)
{
    ProbniIzvor i;
    PROVERI(i.ok);
    Klijent k(i.izvor.port);
    uint8_t b[500 * MAX_PORUKA_B];
    Poruka p = Poruka_Napravi(TipPoruke::REGISTER);
    p.telo.reg = {Uloga::AGREGATOR, 1, 1000};
    const int n = Protokol_Serijalizuj(&p, b, MAX_PORUKA_B);
    for (int j = 0; j < n; ++j) {
        PROVERI(k.PosaljiBajtove(b + j, 1));
        Sleep(1);
    }
    PROVERI(k.Primi(&p) == Prijem::PORUKA && p.tip == TipPoruke::REGISTER_ACK);

    int ukupno = 0;
    for (uint32_t req_id = 1; req_id <= 500; ++req_id) {
        p = Poruka_Napravi(TipPoruke::POWER_REQ);
        p.telo.req = {req_id, 200, 5000};
        ukupno += Protokol_Serijalizuj(&p, b + ukupno, MAX_PORUKA_B);
    }
    PROVERI(k.PosaljiBajtove(b, ukupno));
    for (uint32_t req_id = 1; req_id <= 500; ++req_id) {
        PROVERI(k.Odgovor(req_id, 200));
    }
    PROVERI(k.Trazi(501, 1) && k.Odgovor(501, 0));
}

/// Drugi agregator odmah dobija odbijanje i prekid, a koren radi dalje.
TEST(Izvor_DrugiAgregatorSeOdbija)
{
    ProbniIzvor i;
    PROVERI(i.ok);
    Klijent koren(i.izvor.port);
    PROVERI(koren.Registruj(1));
    for (uint32_t id = 1; id <= 5; ++id) {
        Klijent drugi(i.izvor.port);
        Poruka p;
        PROVERI(drugi.PosaljiRegister(id));
        PROVERI(drugi.Primi(&p) == Prijem::PORUKA && p.tip == TipPoruke::REGISTER_ACK);
        PROVERI(p.telo.ack.status == StatusRegistracije::DUPLI_ID);
        PROVERI(drugi.Prekinut());
    }
    PROVERI(koren.Trazi(1, 100000) && koren.Odgovor(1, 100000));
}

/// Uređaj, zahtev pre registracije i neispravan format prekidaju vezu, a Izvor radi dalje.
TEST(Izvor_NeispravnaVezaSePrekida)
{
    ProbniIzvor i;
    PROVERI(i.ok);
    {
        Klijent uredjaj(i.izvor.port);
        PROVERI(uredjaj.PosaljiRegister(1000, Uloga::UREDJAJ) && uredjaj.Prekinut());
        Klijent bez_registracije(i.izvor.port);
        PROVERI(bez_registracije.Trazi(1, 10) && bez_registracije.Prekinut());
        Klijent smece(i.izvor.port);
        const uint8_t b[] = {0xFF, 0xFF, 0xFF, 0xFF};
        PROVERI(smece.PosaljiBajtove(b, 4) && smece.Prekinut());
    }
    Klijent k(i.izvor.port);
    PROVERI(k.Registruj(1));
    PROVERI(k.Trazi(1, 100000) && k.Odgovor(1, 100000));
    PROVERI(k.Vrati(100001) && k.Prekinut());  // i koren se prekida zbog greške protokola
    PROVERI(i.Prikazuje("dodeljeno=0.000 karantin=100.000"));
    Izvor_Zaustavi(&i.izvor);
    PROVERI_JEDNAKO(4, i.izvor.brojaci.gresaka_protokola);
}

/// Veza koja ništa ne šalje ne zauzima mesto korenu: prekida se, a koren čeka najviše 2 s.
TEST(Izvor_TihaVezaNeBlokiraKoren)
{
    ProbniIzvor i;
    PROVERI(i.ok);
    Klijent tiha1(i.izvor.port);
    Klijent tiha2(i.izvor.port);
    Klijent k(i.izvor.port);
    const ULONGLONG pocetak = GetTickCount64();
    Poruka p;
    PROVERI(k.PosaljiRegister(1));
    PROVERI(k.Primi(&p, IZVOR_REGISTRACIJA_MS + 1500) == Prijem::PORUKA);
    PROVERI(p.telo.ack.status == StatusRegistracije::PRIHVACEN);
    PROVERI(GetTickCount64() - pocetak >= IZVOR_REGISTRACIJA_MS - 100);
    PROVERI(tiha1.Prekinut() && tiha2.Prekinut());
    PROVERI(k.Trazi(1, 5) && k.Odgovor(1, 5));
}

/// REGISTER čiji poslednji bajt stigne posle roka ne prihvata se, ni kada je početak stigao na vreme.
TEST(Izvor_RegisterPosleRoka)
{
    ProbniIzvor i;
    PROVERI(i.ok);
    Klijent k(i.izvor.port);
    // Rok teče od prihvatanja veze, pa se to vreme uzima od Izvora.
    volatile uint64_t* od_ms = &i.izvor.veze[0].od_ms;
    const ULONGLONG kraj = GetTickCount64() + CEKANJE_MS;
    while (*od_ms == 0 && GetTickCount64() < kraj) {
        Sleep(1);
    }
    const uint64_t prihvacena = *od_ms;
    PROVERI(prihvacena != 0);

    uint8_t b[MAX_PORUKA_B];
    Poruka p = Poruka_Napravi(TipPoruke::REGISTER);
    p.telo.reg = {Uloga::AGREGATOR, 1, 1000};
    const int n = Protokol_Serijalizuj(&p, b, MAX_PORUKA_B);
    // Prvi deo budi select() malo pre roka, pa bi sledeća redovna provera roka bila tek posle kraja
    // poruke.
    while (GetTickCount64() - prihvacena < IZVOR_REGISTRACIJA_MS - 40) {
        Sleep(1);
    }
    PROVERI(k.PosaljiBajtove(b, n - 1));
    while (GetTickCount64() - prihvacena <= IZVOR_REGISTRACIJA_MS) {
        Sleep(1);
    }
    k.PosaljiBajtove(b + n - 1, 1);  // pod opterećenjem je veza možda već zatvorena
    PROVERI(k.Prekinut());

    Klijent novi(i.izvor.port);
    PROVERI(novi.Registruj(1));
}

/// Posle prekida koren sme odmah da se vrati, ali njegova stara dodela čeka 2 s.
TEST(Izvor_KarantinIPonovnoPovezivanje)
{
    ProbniIzvor i;
    PROVERI(i.ok);
    {
        Klijent k(i.izvor.port);
        PROVERI(k.Registruj(1));
        PROVERI(k.Trazi(1, 80000) && k.Odgovor(1, 80000));
    }
    const ULONGLONG prekid = GetTickCount64();
    Klijent k(i.izvor.port);
    PROVERI(k.Registruj(1));
    PROVERI(k.Trazi(1, 20001) && k.Odgovor(1, 0));
    PROVERI(k.Trazi(2, 20000) && k.Odgovor(2, 20000));
    uint32_t req_id = 2;
    bool odobreno = false;
    while (!odobreno && GetTickCount64() - prekid < 4000) {
        Poruka p;
        PROVERI(k.Trazi(++req_id, 80000) && k.Primi(&p) == Prijem::PORUKA);
        odobreno = p.telo.resp.odobreno == 1;
        Sleep(10);
    }
    const ULONGLONG trajalo = GetTickCount64() - prekid;
    PROVERI(odobreno);
    PROVERI(trajalo >= Konst::KARANTIN_MS - 50 && trajalo < Konst::KARANTIN_MS + 500);
}

/// Odgovor kasni koliko je podešeno, a za to vreme se obrađuju STATUS i novi zahtevi.
TEST(Izvor_OdlozenOdgovorNeBlokira)
{
    ProbniIzvor i(400);
    PROVERI(i.ok);
    Klijent k(i.izvor.port);
    const ULONGLONG registracija = GetTickCount64();
    PROVERI(k.Registruj(1));
    PROVERI(GetTickCount64() - registracija < 300);  // REGISTER_ACK se ne odlaže

    const ULONGLONG prvi = GetTickCount64();
    PROVERI(k.Trazi(1, 70000) && k.PosaljiStatus(1, 0) && k.PosaljiStatus(2, 1));
    // Snaga je dodeljena odmah po prijemu zahteva, a prikaz stabla ne čeka odgovor.
    PROVERI(i.Prikazuje("dodeljeno=70.000") && i.Prikazuje("    Agregator 2:"));
    PROVERI(GetTickCount64() - prvi < 350);
    Sleep(100);
    const ULONGLONG drugi = GetTickCount64();
    PROVERI(k.Trazi(2, 40000));

    PROVERI(k.Odgovor(1, 70000));
    const ULONGLONG cekao_prvi = GetTickCount64() - prvi;
    PROVERI(k.Odgovor(2, 0));
    const ULONGLONG cekao_drugi = GetTickCount64() - drugi;
    PROVERI(cekao_prvi >= 380 && cekao_prvi < 700);
    PROVERI(cekao_drugi >= 380 && cekao_drugi < 700);
}

/// Koren nestane dok odgovor čeka: odgovor se ne šalje novoj vezi, a snaga ide u karantin.
TEST(Izvor_PrekidDokOdgovorCeka)
{
    ProbniIzvor i(300);
    PROVERI(i.ok);
    {
        Klijent k(i.izvor.port);
        PROVERI(k.Registruj(1) && k.Trazi(1, 60000));
        PROVERI(i.Prikazuje("dodeljeno=60.000"));
    }
    Klijent k(i.izvor.port);
    PROVERI(k.Registruj(1));
    PROVERI(i.Prikazuje("dodeljeno=0.000 karantin=60.000"));
    Poruka p;
    PROVERI(k.Primi(&p, 500) == Prijem::ISTEKLO);
    PROVERI(k.Trazi(1, 40000) && k.Odgovor(1, 40000));
}

/// Koren neko vreme ne čita, pa deo odgovora ostane u izlaznom baferu Izvora. Kada nastavi da čita,
/// dobija sve odgovore redom, iako više ništa ne šalje.
TEST(Izvor_ZaostaliOdgovoriStizu)
{
    constexpr uint32_t ZAHTEVA = 4600;  // oko 63 KB odgovora: uvek staje u izlazni bafer (64 KB)
    ProbniIzvor i;
    PROVERI(i.ok);
    // Baferi soketa su mali, pa najveći deo odgovora čeka kod Izvora. Prihvaćena veza nasleđuje
    // veličinu od slušajućeg soketa.
    const int mali = 1024;
    PROVERI(setsockopt(i.izvor.slusa, SOL_SOCKET, SO_SNDBUF, reinterpret_cast<const char*>(&mali),
                       sizeof(mali)) == 0);
    Klijent k(i.izvor.port, true);
    PROVERI(k.Registruj(1));
    for (uint32_t req_id = 1; req_id <= ZAHTEVA; ++req_id) {
        PROVERI(k.Trazi(req_id, 1));
    }
    PROVERI(i.Prikazuje("dodeljeno=4.600"));  // svi zahtevi su obrađeni pre čitanja
    for (uint32_t req_id = 1; req_id <= ZAHTEVA; ++req_id) {
        PROVERI(k.Odgovor(req_id, 1));
    }
}

/// Koren koji ne čita odgovore se odvaja kada se izlazni bafer napuni, a novi može da se prijavi.
TEST(Izvor_SporKorenSeOdvaja)
{
    ProbniIzvor i;
    PROVERI(i.ok);
    Klijent spor(i.izvor.port, true);
    PROVERI(spor.Registruj(1));
    bool prekinut = false;
    // Kraće od TX_SPOR_MS: vezu mora da prekine pun izlazni bafer, a ne istek vremena.
    const ULONGLONG rok = GetTickCount64() + Konst::TX_SPOR_MS - 500;
    for (uint32_t req_id = 1; !prekinut && GetTickCount64() < rok; ++req_id) {
        prekinut = !spor.Trazi(req_id, 1);
    }
    PROVERI(prekinut);
    Klijent k(i.izvor.port);
    PROVERI(k.Registruj(1));
}

/// Gašenje je brzo u svakom stanju: bez veze, sa tihom vezom, sa korenom i odloženim odgovorom.
TEST(Izvor_GasenjeUSvakomStanju)
{
    for (int stanje = 0; stanje < 4; ++stanje) {
        ProbniIzvor i(stanje == 3 ? 60000 : 0);
        PROVERI(i.ok);
        Klijent k(i.izvor.port);
        if (stanje == 0) {
            k.Zatvori();
        }
        PROVERI(stanje < 2 || k.Registruj(1));
        PROVERI(stanje < 3 || (k.Trazi(1, 500) && i.Prikazuje("dodeljeno=0.500")));
        const ULONGLONG pocetak = GetTickCount64();
        Izvor_Zaustavi(&i.izvor);
        PROVERI(GetTickCount64() - pocetak < 500);
        PROVERI(stanje == 0 || k.Prekinut());
        Izvor_Zaustavi(&i.izvor);  // drugi poziv nema dejstvo
    }
}

/// Gašenje dok koren neprekidno šalje zahteve.
TEST(Izvor_GasenjePodOpterecenjem)
{
    ProbniIzvor i;
    PROVERI(i.ok);
    Klijent k(i.izvor.port);
    PROVERI(k.Registruj(1));
    struct Saobracaj {
        Klijent*      k;
        volatile LONG primljeno;
        static unsigned __stdcall Petlja(void* arg)
        {
            Saobracaj* s = static_cast<Saobracaj*>(arg);
            Poruka p;
            for (uint32_t req_id = 1; s->k->Trazi(req_id, 1) && s->k->Vrati(1); ++req_id) {
                if (s->k->Primi(&p) != Prijem::PORUKA) {
                    break;
                }
                InterlockedIncrement(&s->primljeno);
            }
            return 0;
        }
    } s = {&k, 0};
    const HANDLE nit =
        reinterpret_cast<HANDLE>(_beginthreadex(nullptr, 0, Saobracaj::Petlja, &s, 0, nullptr));
    PROVERI(nit != nullptr);
    const ULONGLONG rok = GetTickCount64() + 10000;
    while (InterlockedCompareExchange(&s.primljeno, 0, 0) <= 100 && GetTickCount64() < rok) {
        Sleep(5);
    }
    const ULONGLONG pocetak = GetTickCount64();
    Izvor_Zaustavi(&i.izvor);
    const ULONGLONG trajalo = GetTickCount64() - pocetak;
    WaitForSingleObject(nit, INFINITE);
    CloseHandle(nit);
    PROVERI(trajalo < 500);
    PROVERI(s.primljeno > 100);
    PROVERI_JEDNAKO(0, i.izvor.brojaci.prekrsaja);
    PROVERI_JEDNAKO(0, i.izvor.brojaci.gresaka_protokola);
}

/// Prikaz raste sa stablom: posle prvog, kratkog prikaza stiže i stablo od 20 čvorova u nizu.
TEST(Izvor_PrikazRasteSaStablom)
{
    ProbniIzvor i;
    PROVERI(i.ok);
    Klijent k(i.izvor.port);
    PROVERI(k.Registruj(1));
    PROVERI(i.Prikazuje("koren: agregator 1"));
    for (uint32_t id = 1; id <= 20; ++id) {
        PROVERI(k.PosaljiStatus(id, id - 1));
    }
    PROVERI(i.Prikazuje("Agregator 20: B=0.000 H=0.000 U=0.000 R=0.000 W=0.000 kW, uredjaja 0, dece 0\n"));
}

/// Zauzet port je greška sa opisom, a Izvor_Zaustavi posle nje je bezbedan.
TEST(Izvor_ZauzetPort)
{
    ProbniIzvor i;
    PROVERI(i.ok);
    const IzvorPodesavanja pod = {i.izvor.port, 1000, 0, 100, SacuvajPrikaz, &i.prikaz};
    Izvor drugi;
    char greska[256] = "";
    PROVERI(!Izvor_Pokreni(&drugi, &pod, greska, sizeof(greska)));
    PROVERI(strstr(greska, "slusanje na portu") != nullptr);
    Izvor_Zaustavi(&drugi);
}

/// 30 pokretanja i gašenja sa korenom ne ostavljaju otvorene handle-ove.
TEST(Izvor_BezCurenjaHandleova)
{
    DWORD pre = 0;
    for (int krug = 0; krug < 35; ++krug) {
        if (krug == 5) {  // prvi krugovi otvaraju handle-ove koje zadržavaju sistemske biblioteke
            PROVERI(GetProcessHandleCount(GetCurrentProcess(), &pre));
        }
        ProbniIzvor i;
        PROVERI(i.ok);
        Klijent k(i.izvor.port);
        PROVERI(k.Registruj(1));
        PROVERI(k.Trazi(1, 10) && k.Odgovor(1, 10));
    }
    DWORD posle = 0;
    PROVERI(GetProcessHandleCount(GetCurrentProcess(), &posle));
    PROVERI(posle <= pre + 2);
}
