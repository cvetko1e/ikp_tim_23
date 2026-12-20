/**
 * @file test_slanje.cpp
 * Testovi slanja (K8): redosled i ZATVORI, pogrešan IdVeze.broj i neispravne poruke, više od
 * 64 veze sa zaostatkom, spor klijent po veličini bafera i po vremenu, PREKINI odmah i posle
 * zaostatka, gašenje sa ostatkom u redu, istek roka za gašenje i ZATVORI posle roka, zapis
 * zatvorene veze koji odbacuje zakasnele poruke, i prekid spore veze koji T_io primeti tek
 * zahvaljujući buđenju.
 * Klijente glumi sam test. Mali SO_RCVBUF na klijentu i mali SO_SNDBUF na serveru brzo pune
 * TCP bafere, pa ostatak poruka ostaje u izlaznom baferu veze u T_send-u.
 */

#include "mreza.h"
#include "protokol.h"
#include "slanje.h"
#include "test_okvir.h"

#include <string.h>

namespace {

constexpr int MALI_BAFER_B = 4096;  ///< SO_SNDBUF servera i SO_RCVBUF klijenta za spore veze

/// Soket koji se zatvara pri izlasku iz testa, i kada PROVERI prekine test ranije.
struct Soket {
    SOCKET s;
    explicit Soket(SOCKET soket = INVALID_SOCKET) : s(soket) {}
    ~Soket() { Soket_Zatvori(&s); }
    Soket(const Soket&) = delete;
    Soket& operator=(const Soket&) = delete;
};

/// Povezan par soketa: `server` je strana koju koristi T_send (neblokirajući, TCP_NODELAY),
/// `klijent` je neblokirajući soket koji čita test.
struct Par {
    Soket server;
    Soket klijent;
};

/// Pravi par preko 127.0.0.1. Za `mali` = true klijent ima mali SO_RCVBUF (postavljen pre
/// connect-a, da bi se odrazio na TCP prozor), a server mali SO_SNDBUF.
bool NapraviPar(Par* par, bool mali)
{
    Soket slusa(Soket_Slusaj(0, 4));
    const uint16_t port = Soket_LokalniPort(slusa.s);
    if (slusa.s == INVALID_SOCKET || port == 0) {
        return false;
    }
    par->klijent.s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (par->klijent.s == INVALID_SOCKET) {
        return false;
    }
    const int velicina = MALI_BAFER_B;
    if (mali && setsockopt(par->klijent.s, SOL_SOCKET, SO_RCVBUF,
                           reinterpret_cast<const char*>(&velicina), sizeof(velicina)) != 0) {
        return false;
    }
    sockaddr_in adresa;
    memset(&adresa, 0, sizeof(adresa));
    adresa.sin_family = AF_INET;
    adresa.sin_port = htons(port);
    inet_pton(AF_INET, "127.0.0.1", &adresa.sin_addr);
    if (connect(par->klijent.s, reinterpret_cast<const sockaddr*>(&adresa), sizeof(adresa)) != 0 ||
        !Soket_Neblokirajuci(par->klijent.s)) {
        return false;
    }
    const ULONGLONG rok = GetTickCount64() + 1000;
    while (par->server.s == INVALID_SOCKET && GetTickCount64() < rok) {
        par->server.s = Soket_Prihvati(slusa.s);
        if (par->server.s == INVALID_SOCKET) {
            Sleep(1);
        }
    }
    if (par->server.s == INVALID_SOCKET) {
        return false;
    }
    return !mali || setsockopt(par->server.s, SOL_SOCKET, SO_SNDBUF,
                               reinterpret_cast<const char*>(&velicina), sizeof(velicina)) == 0;
}

/// Izlazni red i T_send jednog testa. Destruktor zaustavlja T_send pre oslobađanja reda.
struct Izlaz {
    Red    red;
    Slanje slanje;
    bool   red_ok;
    bool   ok;

    explicit Izlaz(const SlanjePodesavanja* pod = nullptr) : red_ok(false), ok(false)
    {
        memset(&red, 0, sizeof(red));
        memset(&slanje, 0, sizeof(slanje));
        red_ok = Red_Inicijalizuj(&red, 256, Konst::RED_MAX);
        ok = red_ok && Slanje_Pokreni(&slanje, &red, pod);
    }

    ~Izlaz()
    {
        Slanje_Oslobodi(&slanje);
        if (red_ok) {
            Red_Oslobodi(&red);
        }
    }

    SlanjeBrojaci Brojaci()
    {
        SlanjeBrojaci b;
        Slanje_Brojaci(&slanje, &b);
        return b;
    }

    Izlaz(const Izlaz&) = delete;
    Izlaz& operator=(const Izlaz&) = delete;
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
        Sleep(1);
    }
    return true;
}

/// STATUS sa rednim brojem u polju id: po njemu klijent proverava redosled.
Poruka Status(IdVeze veza, uint32_t redni)
{
    Poruka p = Poruka_Napravi(TipPoruke::STATUS);
    p.veza = veza;
    p.telo.status.id = redni;
    p.telo.status.parent_id = 7;
    p.telo.status.B = 100000;
    return p;
}

/// Interna poruka (ZATVORI, PREKINI, TICK) za vezu.
Poruka Interna(TipPoruke tip, IdVeze veza)
{
    Poruka p = Poruka_Napravi(tip);
    p.veza = veza;
    return p;
}

/// Šta je klijent primio: STATUS poruke moraju stići redom 0, 1, 2, ...
struct Prijemnik {
    KruzniBafer rx;
    uint32_t    statusa;  ///< STATUS poruka primljenih redom
    uint32_t    drugih;   ///< ostale ispravne poruke
    Poruka      poslednja;
    bool        greska;   ///< STATUS van redosleda ili neispravan format
    bool        kraj;     ///< recv() je vratio 0 ili grešku

    Prijemnik() : statusa(0), drugih(0), greska(false), kraj(false)
    {
        memset(&rx, 0, sizeof(rx));
        poslednja = Poruka_Napravi(TipPoruke::NEPOZNATA);
        KruzniBafer_Inicijalizuj(&rx, 8192);
    }
    ~Prijemnik() { KruzniBafer_Oslobodi(&rx); }

    Prijemnik(const Prijemnik&) = delete;
    Prijemnik& operator=(const Prijemnik&) = delete;
};

/// Čita sa neblokirajućeg klijenta sve što je stiglo i proverava poruke.
void Procitaj(SOCKET s, Prijemnik* pr)
{
    while (!pr->kraj) {
        uint32_t slobodno = 0;
        uint8_t* deo = KruzniBafer_SlobodanDeo(&pr->rx, &slobodno);
        if (slobodno > 0) {
            const int n = recv(s, reinterpret_cast<char*>(deo), static_cast<int>(slobodno), 0);
            if (n > 0) {
                KruzniBafer_PotvrdiUpis(&pr->rx, static_cast<uint32_t>(n));
            } else if (n == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK) {
                slobodno = 0;
            } else {
                pr->kraj = true;
            }
        }
        Poruka p;
        int r;
        while ((r = Protokol_Izvuci(&pr->rx, &p)) == 1) {
            pr->poslednja = p;
            if (p.tip != TipPoruke::STATUS) {
                ++pr->drugih;
            } else if (p.telo.status.id == pr->statusa) {
                ++pr->statusa;
            } else {
                pr->greska = true;
            }
        }
        if (r < 0) {
            pr->greska = true;
            return;
        }
        if (slobodno == 0) {
            return;
        }
    }
}

/// Čita dok klijent ne primi `statusa` STATUS poruka i `drugih` ostalih, najviše `ms`.
bool PrimiSve(SOCKET s, Prijemnik* pr, uint32_t statusa, uint32_t drugih, DWORD ms)
{
    return Cekaj(
        [&] {
            Procitaj(s, pr);
            return pr->greska || pr->kraj || (pr->statusa >= statusa && pr->drugih >= drugih);
        },
        ms) &&
           !pr->greska && pr->statusa == statusa && pr->drugih == drugih;
}

/// Čeka da klijent vidi kraj veze (recv vrati 0 ili grešku), najviše `ms`.
bool CekajKraj(SOCKET s, Prijemnik* pr, DWORD ms)
{
    return Cekaj(
        [&] {
            Procitaj(s, pr);
            return pr->kraj;
        },
        ms);
}

/// Da li je soket i dalje otvoren handle.
bool Otvoren(SOCKET s)
{
    int tip = 0;
    int duzina = static_cast<int>(sizeof(tip));
    return getsockopt(s, SOL_SOCKET, SO_TYPE, reinterpret_cast<char*>(&tip), &duzina) == 0;
}

/// Povratni poziv buđenja za testove bez Mreze: samo broji pozive.
void BrojiBudjenja(void* kontekst)
{
    InterlockedIncrement(static_cast<volatile LONG*>(kontekst));
}

SlanjePodesavanja Podesavanja(uint32_t tx_max_b, uint32_t spor_ms, uint32_t gasenje_ms,
                              volatile LONG* budjenja)
{
    SlanjePodesavanja pod = Slanje_Podrazumevano();
    pod.tx_max_b = tx_max_b;
    pod.spor_ms = spor_ms;
    pod.gasenje_ms = gasenje_ms;
    pod.probudi = budjenja != nullptr ? BrojiBudjenja : nullptr;
    pod.kontekst = const_cast<LONG*>(budjenja);
    return pod;
}

/// Šalje STATUS poruke (redni brojevi od 0) u talasima od `talas` poruka dok veza ne ostane
/// sa neposlatim bajtovima u T_send-u. Windows prima ceo send() dok TCP bafer nije pun, i kada
/// je veći od SO_SNDBUF, pa prvi talas obično ode ceo, a zaostatak ostaje tek od drugog.
/// Vraća broj poslatih poruka, ili 0 ako zaostatak nije nastao. U *pre_talasa (ako nije
/// nullptr) upisuje GetTickCount64() pre poslednjeg talasa: zaostatak nije nastao pre toga.
uint32_t NapraviZaostatak(Izlaz* iz, IdVeze id, uint32_t talas, ULONGLONG* pre_talasa = nullptr)
{
    const uint64_t pre = iz->Brojaci().poruka;
    uint32_t redni = 0;
    for (int t = 0; t < 20; ++t) {
        if (pre_talasa != nullptr) {
            *pre_talasa = GetTickCount64();
        }
        for (uint32_t i = 0; i < talas; ++i) {
            const Poruka p = Status(id, redni++);
            if (!Red_Stavi(&iz->red, &p)) {
                return 0;
            }
        }
        if (!Cekaj([&] { return iz->Brojaci().poruka == pre + redni; }, 1000)) {
            return 0;
        }
        if (Cekaj([&] { return iz->Brojaci().sa_podacima > 0; }, 30)) {
            return redni;
        }
    }
    return 0;
}

}  // namespace

TEST(Slanje_PokretanjeBezRedaNeuspeva)
{
    Slanje s;
    PROVERI(!Slanje_Pokreni(&s, nullptr, nullptr));
    Slanje_Zaustavi(&s);
    Slanje_Oslobodi(&s);
    Slanje_Oslobodi(&s);

    const SlanjePodesavanja pod = Slanje_Podrazumevano();
    PROVERI_JEDNAKO(Konst::TX_MAX_B, pod.tx_max_b);
    PROVERI_JEDNAKO(Konst::TX_SPOR_MS, pod.spor_ms);
    PROVERI_JEDNAKO(Konst::GASENJE_SLANJE_MS, pod.gasenje_ms);
    PROVERI(pod.probudi == nullptr);
}

TEST(Slanje_PorukeStizuRedomIZatvori)
{
    Par par;
    PROVERI(NapraviPar(&par, false));
    Izlaz iz;
    PROVERI(iz.ok);
    const IdVeze id = {par.server.s, 7};

    constexpr uint32_t BROJ = 2000;
    for (uint32_t i = 0; i < BROJ; ++i) {
        const Poruka p = Status(id, i);
        PROVERI(Red_Stavi(&iz.red, &p));
        if (i == BROJ / 2) {
            Poruka r = Interna(TipPoruke::REVOKE, id);
            r.telo.revoke.razlog = Razlog::GASENJE;
            PROVERI(Red_Stavi(&iz.red, &r));
        }
    }
    Prijemnik pr;
    PROVERI(PrimiSve(par.klijent.s, &pr, BROJ, 1, 3000));

    const Poruka z = Interna(TipPoruke::ZATVORI, id);
    PROVERI(Red_Stavi(&iz.red, &z));
    par.server.s = INVALID_SOCKET;  // sada ga zatvara T_send
    PROVERI(Cekaj([&] { return iz.Brojaci().zatvoreno == 1; }, 1000));
    PROVERI(CekajKraj(par.klijent.s, &pr, 1000));

    const SlanjeBrojaci b = iz.Brojaci();
    PROVERI_JEDNAKO(BROJ + 1, b.poruka);
    PROVERI_JEDNAKO(BROJ * (ZAGLAVLJE_B + TELO_STATUS_B) + ZAGLAVLJE_B + TELO_REVOKE_B, b.bajtova);
    PROVERI_JEDNAKO(0, b.odbaceno);
    PROVERI(Cekaj([&] { return iz.Brojaci().veza == 0; }, 1000));  // ZATVORENA se ne broji
}

TEST(Slanje_ZatvoriBezBaferaIPogresanBroj)
{
    Par a;
    Par b;
    PROVERI(NapraviPar(&a, false));
    PROVERI(NapraviPar(&b, false));
    Izlaz iz;
    PROVERI(iz.ok);

    // ZATVORI za vezu kojoj ništa nije slato: T_send nema bafer, ali soket zatvara.
    const Poruka za = Interna(TipPoruke::ZATVORI, {a.server.s, 3});
    PROVERI(Red_Stavi(&iz.red, &za));
    a.server.s = INVALID_SOCKET;  // sada ga zatvara T_send
    PROVERI(Cekaj([&] { return iz.Brojaci().zatvoreno == 1; }, 1000));
    Prijemnik pa;
    PROVERI(CekajKraj(a.klijent.s, &pa, 1000));

    // Pogrešan broj ne sme da zatvori ni da piše u tuđu vezu na istom soketu.
    const IdVeze id = {b.server.s, 5};
    Poruka p = Status(id, 0);
    PROVERI(Red_Stavi(&iz.red, &p));
    const Poruka stara_z = Interna(TipPoruke::ZATVORI, {b.server.s, 4});
    PROVERI(Red_Stavi(&iz.red, &stara_z));
    const Poruka stara_p = Status({b.server.s, 6}, 99);
    PROVERI(Red_Stavi(&iz.red, &stara_p));
    p = Status(id, 1);
    PROVERI(Red_Stavi(&iz.red, &p));
    Prijemnik pb;
    PROVERI(PrimiSve(b.klijent.s, &pb, 2, 0, 1000));
    PROVERI(Cekaj([&] { return iz.Brojaci().odbaceno == 2; }, 1000));
    PROVERI(!pb.kraj);
    PROVERI_JEDNAKO(1, iz.Brojaci().zatvoreno);

    const Poruka zb = Interna(TipPoruke::ZATVORI, id);
    PROVERI(Red_Stavi(&iz.red, &zb));
    b.server.s = INVALID_SOCKET;  // sada ga zatvara T_send
    PROVERI(Cekaj([&] { return iz.Brojaci().zatvoreno == 2; }, 1000));
    PROVERI(CekajKraj(b.klijent.s, &pb, 1000));
    PROVERI_JEDNAKO(2, pb.statusa);
}

TEST(Slanje_NeispravnePorukeSeOdbacuju)
{
    Par par;
    PROVERI(NapraviPar(&par, false));
    Izlaz iz;
    PROVERI(iz.ok);
    const IdVeze id = {par.server.s, 1};

    Poruka p = Interna(TipPoruke::TICK, id);  // interna poruka koju T_send ne prima
    PROVERI(Red_Stavi(&iz.red, &p));
    p = Status({par.server.s, 0}, 0);  // broj 0 = nije veza
    PROVERI(Red_Stavi(&iz.red, &p));
    p = Status({INVALID_SOCKET, 1}, 0);
    PROVERI(Red_Stavi(&iz.red, &p));
    p = Poruka_Napravi(TipPoruke::REGISTER);  // vrednost uloge koju format ne dozvoljava
    p.veza = id;
    p.telo.reg.tip_klijenta = static_cast<Uloga>(9);
    PROVERI(Red_Stavi(&iz.red, &p));
    p = Status(id, 0);
    PROVERI(Red_Stavi(&iz.red, &p));

    Prijemnik pr;
    PROVERI(PrimiSve(par.klijent.s, &pr, 1, 0, 1000));
    PROVERI(Cekaj([&] { return iz.Brojaci().odbaceno == 4; }, 1000));
    PROVERI_JEDNAKO(1, iz.Brojaci().poruka);
}

TEST(Slanje_ViseOd64VezaSaZaostatkom)
{
    constexpr uint32_t VEZA = 100;
    constexpr uint32_t PORUKA = 600;  // 21,6 KB po vezi: više nego što staje u male TCP bafere
    Par* parovi = new Par[VEZA];
    struct Brisac {
        Par* p;
        ~Brisac() { delete[] p; }
    } brisac = {parovi};
    for (uint32_t i = 0; i < VEZA; ++i) {
        PROVERI(NapraviPar(&parovi[i], true));
    }
    const SlanjePodesavanja pod = Podesavanja(Konst::TX_MAX_B, 30000, 1000, nullptr);
    Izlaz iz(&pod);
    PROVERI(iz.ok);

    for (uint32_t k = 0; k < PORUKA; ++k) {
        for (uint32_t i = 0; i < VEZA; ++i) {
            const Poruka p = Status({parovi[i].server.s, i + 1}, k);
            PROVERI(Red_Stavi(&iz.red, &p));
        }
    }
    // Klijenti još ne čitaju, pa zaostatak ima više od 64 veze: dve grupe za select().
    PROVERI(Cekaj([&] { return iz.Brojaci().poruka == VEZA * PORUKA; }, 5000));
    PROVERI(Cekaj([&] { return iz.Brojaci().sa_podacima > FD_SETSIZE; }, 2000));

    Prijemnik* pr = new Prijemnik[VEZA];
    struct BrisacPr {
        Prijemnik* p;
        ~BrisacPr() { delete[] p; }
    } brisac_pr = {pr};
    // Čitaju samo klijenti od prve do poslednje veze u opsegu; ostali i dalje ne čitaju.
    auto Primaju = [&](uint32_t od, uint32_t do_) {
        return Cekaj(
            [&] {
                bool sve = true;
                for (uint32_t i = od; i < do_; ++i) {
                    Procitaj(parovi[i].klijent.s, &pr[i]);
                    sve = sve && (pr[i].statusa == PORUKA || pr[i].greska || pr[i].kraj);
                }
                return sve;
            },
            10000);
    };
    // Prvih FD_SETSIZE veza (prva grupa) i dalje ne čita, a poslednje moraju da prime sve.
    PROVERI(Primaju(FD_SETSIZE, VEZA));
    PROVERI(iz.Brojaci().sa_podacima >= FD_SETSIZE - 1);
    PROVERI(Primaju(0, VEZA));
    for (uint32_t i = 0; i < VEZA; ++i) {
        PROVERI(!pr[i].greska);
        PROVERI(!pr[i].kraj);
        PROVERI_JEDNAKO(PORUKA, pr[i].statusa);
    }
    const SlanjeBrojaci b = iz.Brojaci();
    PROVERI(b.najvise_sa_podacima > FD_SETSIZE);
    PROVERI_JEDNAKO(0, b.prekinuto_sporih);
    PROVERI_JEDNAKO(uint64_t(VEZA) * PORUKA * (ZAGLAVLJE_B + TELO_STATUS_B), b.bajtova);
    PROVERI(Cekaj([&] { return iz.Brojaci().sa_podacima == 0; }, 1000));
    PROVERI_JEDNAKO(VEZA, iz.Brojaci().veza);
}

TEST(Slanje_SporKlijentPrekoMaxBafera)
{
    Par spor;
    Par brz;
    PROVERI(NapraviPar(&spor, true));
    PROVERI(NapraviPar(&brz, false));
    volatile LONG budjenja = 0;
    const SlanjePodesavanja pod = Podesavanja(16 * 1024, 30000, 1000, &budjenja);
    Izlaz iz(&pod);
    PROVERI(iz.ok);
    const IdVeze id_spor = {spor.server.s, 1};
    const IdVeze id_brz = {brz.server.s, 2};

    constexpr uint32_t BROJ = 2000;  // 72 KB za sporu vezu: mnogo više od 16 KB + TCP bafera
    for (uint32_t i = 0; i < BROJ; ++i) {
        Poruka p = Status(id_spor, i);
        PROVERI(Red_Stavi(&iz.red, &p));
        if (i % 10 == 0) {
            p = Status(id_brz, i / 10);
            PROVERI(Red_Stavi(&iz.red, &p));
        }
    }
    Prijemnik pb;
    PROVERI(PrimiSve(brz.klijent.s, &pb, BROJ / 10, 0, 2000));
    PROVERI(Cekaj([&] { return iz.Brojaci().prekinuto_sporih == 1; }, 1000));
    PROVERI(Cekaj([&] { return InterlockedCompareExchange(&budjenja, 0, 0) >= 1; }, 1000));
    PROVERI(iz.Brojaci().odbaceno > 0);  // poruke posle prekida

    // shutdown(SD_BOTH) je pozvan: recv na serverskoj strani odmah vraća WSAESHUTDOWN.
    char bajt = 0;
    PROVERI(recv(spor.server.s, &bajt, 1, 0) == SOCKET_ERROR);
    PROVERI_JEDNAKO(WSAESHUTDOWN, WSAGetLastError());

    const Poruka z = Interna(TipPoruke::ZATVORI, id_spor);
    PROVERI(Red_Stavi(&iz.red, &z));
    spor.server.s = INVALID_SOCKET;  // sada ga zatvara T_send
    PROVERI(Cekaj([&] { return iz.Brojaci().zatvoreno == 1; }, 1000));
    PROVERI_JEDNAKO(0, iz.Brojaci().prekinuto_na_zahtev);
}

TEST(Slanje_SporKlijentPoVremenu)
{
    Par spor;
    PROVERI(NapraviPar(&spor, true));
    volatile LONG budjenja = 0;
    const SlanjePodesavanja pod = Podesavanja(1024 * 1024, 300, 1000, &budjenja);
    Izlaz iz(&pod);
    PROVERI(iz.ok);
    const IdVeze id = {spor.server.s, 1};

    ULONGLONG pocetak = 0;  // zaostatak (od_ms) nije nastao pre ovog trenutka
    PROVERI(NapraviZaostatak(&iz, id, 500, &pocetak) > 0);
    PROVERI(Cekaj([&] { return iz.Brojaci().prekinuto_sporih == 1; }, 3000));
    const ULONGLONG trajanje = GetTickCount64() - pocetak;
    PROVERI(trajanje >= 300);  // isti sat kao u T_send-u, pa je donja granica tačna
    PROVERI(trajanje < 2000);
    PROVERI(Cekaj([&] { return InterlockedCompareExchange(&budjenja, 0, 0) >= 1; }, 1000));

    const Poruka z = Interna(TipPoruke::ZATVORI, id);
    PROVERI(Red_Stavi(&iz.red, &z));
    spor.server.s = INVALID_SOCKET;  // sada ga zatvara T_send
    PROVERI(Cekaj([&] { return iz.Brojaci().zatvoreno == 1; }, 1000));
}

TEST(Slanje_PrekiniOdmahPosleOdgovora)
{
    Par par;
    PROVERI(NapraviPar(&par, false));
    volatile LONG budjenja = 0;
    const SlanjePodesavanja pod = Podesavanja(Konst::TX_MAX_B, 30000, 1000, &budjenja);
    Izlaz iz(&pod);
    PROVERI(iz.ok);
    const IdVeze id = {par.server.s, 9};

    Poruka ack = Interna(TipPoruke::REGISTER_ACK, id);
    ack.telo.ack.status = StatusRegistracije::DUPLI_ID;
    ack.telo.ack.parent_id = 3;
    PROVERI(Red_Stavi(&iz.red, &ack));
    Poruka p = Interna(TipPoruke::PREKINI, id);
    PROVERI(Red_Stavi(&iz.red, &p));
    p = Status(id, 0);  // posle PREKINI se odbacuje
    PROVERI(Red_Stavi(&iz.red, &p));

    Prijemnik pr;
    PROVERI(CekajKraj(par.klijent.s, &pr, 1000));
    PROVERI(!pr.greska);
    PROVERI_JEDNAKO(1, pr.drugih);
    PROVERI_JEDNAKO(0, pr.statusa);
    PROVERI(pr.poslednja.tip == TipPoruke::REGISTER_ACK);
    PROVERI(pr.poslednja.telo.ack.status == StatusRegistracije::DUPLI_ID);
    PROVERI(Cekaj([&] { return iz.Brojaci().odbaceno == 1; }, 1000));
    PROVERI_JEDNAKO(1, iz.Brojaci().prekinuto_na_zahtev);
    PROVERI(Cekaj([&] { return InterlockedCompareExchange(&budjenja, 0, 0) >= 1; }, 1000));

    // Veza i dalje ima zapis dok ne stigne ZATVORI (posle DISCONNECT-a).
    PROVERI_JEDNAKO(1, iz.Brojaci().veza);
    const Poruka z = Interna(TipPoruke::ZATVORI, id);
    PROVERI(Red_Stavi(&iz.red, &z));
    par.server.s = INVALID_SOCKET;  // sada ga zatvara T_send
    PROVERI(Cekaj([&] { return iz.Brojaci().zatvoreno == 1; }, 1000));
}

TEST(Slanje_PrekiniCekaZaostatak)
{
    Par par;
    PROVERI(NapraviPar(&par, true));
    const SlanjePodesavanja pod = Podesavanja(Konst::TX_MAX_B, 30000, 1000, nullptr);
    Izlaz iz(&pod);
    PROVERI(iz.ok);
    const IdVeze id = {par.server.s, 2};

    const uint32_t broj = NapraviZaostatak(&iz, id, 500);
    PROVERI(broj > 0);
    const Poruka pk = Interna(TipPoruke::PREKINI, id);
    PROVERI(Red_Stavi(&iz.red, &pk));
    Sleep(100);
    PROVERI_JEDNAKO(1, iz.Brojaci().sa_podacima);
    PROVERI_JEDNAKO(0, iz.Brojaci().prekinuto_na_zahtev);  // čeka da se bafer isprazni

    Prijemnik pr;
    PROVERI(CekajKraj(par.klijent.s, &pr, 3000));
    PROVERI(!pr.greska);
    PROVERI_JEDNAKO(broj, pr.statusa);
    PROVERI_JEDNAKO(1, iz.Brojaci().prekinuto_na_zahtev);

    const Poruka z = Interna(TipPoruke::ZATVORI, id);
    PROVERI(Red_Stavi(&iz.red, &z));
    par.server.s = INVALID_SOCKET;  // sada ga zatvara T_send
    PROVERI(Cekaj([&] { return iz.Brojaci().zatvoreno == 1; }, 1000));
}

TEST(Slanje_GasenjeSaljeOstatakReda)
{
    Par par;
    PROVERI(NapraviPar(&par, false));
    Izlaz iz;
    PROVERI(iz.ok);
    const IdVeze id = {par.server.s, 1};

    constexpr uint32_t BROJ = 500;
    for (uint32_t i = 0; i < BROJ; ++i) {
        const Poruka p = Status(id, i);
        PROVERI(Red_Stavi(&iz.red, &p));
    }
    const ULONGLONG pocetak = GetTickCount64();
    Slanje_Zaustavi(&iz.slanje);
    PROVERI(GetTickCount64() - pocetak < 1000);
    PROVERI(Red_JeZatvoren(&iz.red));

    Prijemnik pr;
    PROVERI(PrimiSve(par.klijent.s, &pr, BROJ, 0, 2000));
    const SlanjeBrojaci b = iz.Brojaci();
    PROVERI_JEDNAKO(BROJ, b.poruka);
    PROVERI_JEDNAKO(0, b.neposlato_b);
    PROVERI(Otvoren(par.server.s));  // bez ZATVORI soket pripada T_io
    Slanje_Zaustavi(&iz.slanje);     // drugi poziv nema efekta
}

TEST(Slanje_GasenjeRokIstice)
{
    Par spor;
    Par predat;
    PROVERI(NapraviPar(&spor, true));
    PROVERI(NapraviPar(&predat, false));
    const SlanjePodesavanja pod = Podesavanja(1024 * 1024, 30000, 200, nullptr);
    Izlaz iz(&pod);
    PROVERI(iz.ok);
    const IdVeze id = {spor.server.s, 1};

    PROVERI(NapraviZaostatak(&iz, id, 500) > 0);
    const Poruka z = Interna(TipPoruke::ZATVORI, {predat.server.s, 2});
    PROVERI(Red_Stavi(&iz.red, &z));
    const SOCKET predat_s = predat.server.s;
    predat.server.s = INVALID_SOCKET;  // sada ga zatvara T_send

    const ULONGLONG pocetak = GetTickCount64();
    Slanje_Zaustavi(&iz.slanje);
    const ULONGLONG trajanje = GetTickCount64() - pocetak;
    PROVERI(trajanje >= 150);
    PROVERI(trajanje < 1000);

    const SlanjeBrojaci b = iz.Brojaci();
    PROVERI(b.neposlato_b > 0);
    PROVERI_JEDNAKO(1, b.zatvoreno);
    PROVERI(!Otvoren(predat_s));
    Prijemnik pr;
    PROVERI(CekajKraj(predat.klijent.s, &pr, 1000));
    PROVERI(Otvoren(spor.server.s));  // T_io ga još čita; zatvara ga ona u koraku 4
}

TEST(Slanje_PosleRokaSamoZatvori)
{
    // Red je pun i zatvoren pre pokretanja, a rok za gašenje je 0: T_send ne sme ništa da
    // pošalje, ali mora da izvrši svaki ZATVORI, inače bi predati soketi ostali otvoreni.
    Par a;
    Par b;
    PROVERI(NapraviPar(&a, false));
    PROVERI(NapraviPar(&b, false));
    Red red;
    memset(&red, 0, sizeof(red));
    PROVERI(Red_Inicijalizuj(&red, 16, 1024));
    Slanje slanje;
    memset(&slanje, 0, sizeof(slanje));
    struct Ciscenje {
        Slanje* s;
        Red*    r;
        ~Ciscenje()
        {
            Slanje_Oslobodi(s);
            Red_Oslobodi(r);
        }
    } ciscenje = {&slanje, &red};

    const IdVeze ia = {a.server.s, 1};
    const IdVeze ib = {b.server.s, 2};
    Poruka p = Status(ia, 0);
    PROVERI(Red_Stavi(&red, &p));
    p = Status(ia, 1);
    PROVERI(Red_Stavi(&red, &p));
    p = Interna(TipPoruke::ZATVORI, ia);
    PROVERI(Red_Stavi(&red, &p));
    p = Interna(TipPoruke::ZATVORI, ia);  // ponovljen: ne sme da zatvori ništa drugo
    PROVERI(Red_Stavi(&red, &p));
    p = Status(ib, 0);
    PROVERI(Red_Stavi(&red, &p));
    p = Interna(TipPoruke::PREKINI, ib);
    PROVERI(Red_Stavi(&red, &p));
    p = Interna(TipPoruke::ZATVORI, ib);
    PROVERI(Red_Stavi(&red, &p));
    Red_Zatvori(&red);
    a.server.s = INVALID_SOCKET;  // oba soketa sada zatvara T_send
    b.server.s = INVALID_SOCKET;

    const SlanjePodesavanja pod = Podesavanja(Konst::TX_MAX_B, 30000, 0, nullptr);
    PROVERI(Slanje_Pokreni(&slanje, &red, &pod));
    Slanje_Zaustavi(&slanje);

    SlanjeBrojaci br;
    Slanje_Brojaci(&slanje, &br);
    PROVERI_JEDNAKO(2, br.zatvoreno);
    PROVERI_JEDNAKO(0, br.poruka);
    PROVERI_JEDNAKO(0, br.bajtova);
    PROVERI_JEDNAKO(5, br.odbaceno);  // tri STATUS, PREKINI i ponovljeni ZATVORI
    Prijemnik pa;
    Prijemnik pb;
    PROVERI(CekajKraj(a.klijent.s, &pa, 1000));
    PROVERI(CekajKraj(b.klijent.s, &pb, 1000));
    PROVERI_JEDNAKO(0, pa.statusa);
    PROVERI_JEDNAKO(0, pb.statusa);
}

TEST(Slanje_ZatvorenaVezaPamtiBroj)
{
    Par a;
    PROVERI(NapraviPar(&a, false));
    Izlaz iz;
    PROVERI(iz.ok);
    const SOCKET handle = a.server.s;
    const IdVeze stara = {handle, 5};

    Poruka p = Status(stara, 0);
    PROVERI(Red_Stavi(&iz.red, &p));
    Prijemnik pa;
    PROVERI(PrimiSve(a.klijent.s, &pa, 1, 0, 1000));
    p = Interna(TipPoruke::ZATVORI, stara);
    PROVERI(Red_Stavi(&iz.red, &p));
    a.server.s = INVALID_SOCKET;  // sada ga zatvara T_send
    PROVERI(Cekaj([&] { return iz.Brojaci().zatvoreno == 1; }, 1000));
    PROVERI(CekajKraj(a.klijent.s, &pa, 1000));

    // Zakasnela poruka, ponovljen ZATVORI i ZATVORI još starije veze se odbacuju: handle je
    // možda već dobila nova veza.
    p = Status(stara, 1);
    PROVERI(Red_Stavi(&iz.red, &p));
    p = Interna(TipPoruke::ZATVORI, stara);
    PROVERI(Red_Stavi(&iz.red, &p));
    p = Interna(TipPoruke::ZATVORI, {handle, 4});
    PROVERI(Red_Stavi(&iz.red, &p));
    PROVERI(Cekaj([&] { return iz.Brojaci().odbaceno == 3; }, 1000));
    PROVERI_JEDNAKO(1, iz.Brojaci().zatvoreno);

    // Nova veza sa većim brojem radi normalno. Windows joj obično da isti handle, pa se tada
    // proverava i ponovno korišćenje zapisa.
    Par b;
    PROVERI(NapraviPar(&b, false));
    const IdVeze nova = {b.server.s, 6};
    p = Status(nova, 0);
    PROVERI(Red_Stavi(&iz.red, &p));
    Prijemnik pb;
    PROVERI(PrimiSve(b.klijent.s, &pb, 1, 0, 1000));
    p = Interna(TipPoruke::ZATVORI, nova);
    PROVERI(Red_Stavi(&iz.red, &p));
    b.server.s = INVALID_SOCKET;  // sada ga zatvara T_send
    PROVERI(Cekaj([&] { return iz.Brojaci().zatvoreno == 2; }, 1000));
    PROVERI(CekajKraj(b.klijent.s, &pb, 1000));
    PROVERI_JEDNAKO(3, iz.Brojaci().odbaceno);
}

TEST(Slanje_MrezaPrijavljujePrekidSporeVeze)
{
    Red ulaz;
    memset(&ulaz, 0, sizeof(ulaz));
    PROVERI(Red_Inicijalizuj(&ulaz, 64, 8192));
    Mreza mreza;
    memset(&mreza, 0, sizeof(mreza));
    SOCKET slusa = Soket_Slusaj(0, Konst::LISTEN_RED);
    const uint16_t port = Soket_LokalniPort(slusa);
    if (slusa == INVALID_SOCKET || port == 0 || !Mreza_Pokreni(&mreza, &ulaz, slusa)) {
        Soket_Zatvori(&slusa);
        Red_Oslobodi(&ulaz);
        PROVERI(false);
    }
    // Gasi prijem posle T_send-a (Izlaz je deklarisan kasnije, pa se uništava ranije). Soket
    // čiji je prekid test preuzeo, a ZATVORI još nije predao, i sokete iz neprocitanih
    // DISCONNECT-a zatvara sam, kao T_send na ZATVORI.
    struct Gasenje {
        Mreza* m;
        Red*   r;
        SOCKET preuzet;
        ~Gasenje()
        {
            Mreza_Oslobodi(m);
            Soket_Zatvori(&preuzet);
            Red_Zatvori(r);
            Poruka p;
            while (Red_Uzmi(r, &p, 0) == IshodReda::Preuzeto) {
                if (p.tip == TipPoruke::DISCONNECT) {
                    Soket_Zatvori(&p.veza.soket);
                }
            }
            Red_Oslobodi(r);
        }
    } gasenje = {&mreza, &ulaz, INVALID_SOCKET};

    const SlanjePodesavanja pod =
        Podesavanja(16 * 1024, 30000, 1000, nullptr);
    SlanjePodesavanja sa_budjenjem = pod;
    sa_budjenjem.probudi = Mreza_ProbudiIoPovratno;
    sa_budjenjem.kontekst = &mreza;
    Izlaz iz(&sa_budjenjem);
    PROVERI(iz.ok);

    // Klijent sa malim prijemnim baferom se registruje, pa prestane da čita.
    Soket klijent(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
    const int velicina = MALI_BAFER_B;
    PROVERI(setsockopt(klijent.s, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&velicina),
                       sizeof(velicina)) == 0);
    sockaddr_in adresa;
    memset(&adresa, 0, sizeof(adresa));
    adresa.sin_family = AF_INET;
    adresa.sin_port = htons(port);
    inet_pton(AF_INET, "127.0.0.1", &adresa.sin_addr);
    PROVERI(connect(klijent.s, reinterpret_cast<const sockaddr*>(&adresa), sizeof(adresa)) == 0);
    Poruka reg = Poruka_Napravi(TipPoruke::REGISTER);
    reg.telo.reg.tip_klijenta = Uloga::UREDJAJ;
    reg.telo.reg.id = 1000;
    uint8_t buf[MAX_PORUKA_B];
    const int n = Protokol_Serijalizuj(&reg, buf, MAX_PORUKA_B);
    PROVERI(send(klijent.s, reinterpret_cast<const char*>(buf), n, 0) == n);

    Poruka p;
    PROVERI(Red_Uzmi(&ulaz, &p, 2000) == IshodReda::Preuzeto);
    PROVERI(p.tip == TipPoruke::REGISTER);
    const IdVeze id = p.veza;
    PROVERI(setsockopt(id.soket, SOL_SOCKET, SO_SNDBUF, reinterpret_cast<const char*>(&velicina),
                       sizeof(velicina)) == 0);

    // T_send prekida sporu vezu; T_io to primeti samo zato što je probuđena.
    const ULONGLONG pocetak = GetTickCount64();
    for (uint32_t i = 0; i < 2000; ++i) {
        const Poruka s = Status(id, i);
        PROVERI(Red_Stavi(&iz.red, &s));
    }
    PROVERI(Red_Uzmi(&ulaz, &p, 2000) == IshodReda::Preuzeto);
    PROVERI(p.tip == TipPoruke::DISCONNECT);
    gasenje.preuzet = p.veza.soket;  // T_io ga više nema; do ZATVORI pripada testu
    PROVERI_JEDNAKO(id.broj, p.veza.broj);
    PROVERI(p.veza.soket == id.soket);
    PROVERI(GetTickCount64() - pocetak < 1000);
    PROVERI_JEDNAKO(1, iz.Brojaci().prekinuto_sporih);

    // Posle DISCONNECT-a T_obrada šalje ZATVORI, a T_send zatvara soket.
    const Poruka z = Interna(TipPoruke::ZATVORI, id);
    PROVERI(Red_Stavi(&iz.red, &z));
    gasenje.preuzet = INVALID_SOCKET;  // sada ga zatvara T_send
    PROVERI(Cekaj([&] { return iz.Brojaci().zatvoreno == 1; }, 1000));
    PROVERI(Cekaj([&] {
        MrezaBrojaci mb;
        Mreza_Brojaci(&mreza, &mb);
        return mb.aktivnih_veza == 0;
    }, 1000));
}
