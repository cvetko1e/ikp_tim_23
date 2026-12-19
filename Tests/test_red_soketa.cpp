/**
 * @file test_red_soketa.cpp
 * Testovi reda novih veza (K7): kapacitet, FIFO, prelazak preko kraja, zatvaranje i četiri
 * proizvođača sa jednim potrošačem.
 */

#include "red_soketa.h"
#include "test_okvir.h"

namespace {

struct TestRed {
    RedSoketa red = {};

    /// Oslobađa red i kada PROVERI prekine test.
    ~TestRed()
    {
        RedSoketa_Oslobodi(&red);
    }
};

/// Pravi prepoznatljivu vezu sa probnom 64-bitnom vrednošću soketa.
NovaVeza Veza(uint32_t broj)
{
    return {{static_cast<SOCKET>(0x100000000ULL + broj), broj}, broj % 2 == 0};
}

/// Proverava redosled i sva polja veza iz zadatog opsega.
void ProveriVeze(RedSoketa* red, uint32_t prva, uint32_t poslednja)
{
    for (uint32_t i = prva; i <= poslednja; ++i) {
        const NovaVeza ocekivana = Veza(i);
        NovaVeza v;
        PROVERI(RedSoketa_Uzmi(red, &v));
        PROVERI_JEDNAKO(ocekivana.id.broj, v.id.broj);
        PROVERI_JEDNAKO(ocekivana.id.soket, v.id.soket);
        PROVERI_JEDNAKO(ocekivana.roditelj, v.roditelj);
    }
}

}  // namespace

/// Oslobađanje je bezbedno posle neuspeha i posle prethodnog oslobađanja.
TEST(RedSoketa_NeispravanKapacitetIOslobadjanjeDvaput)
{
    RedSoketa red;
    PROVERI(!RedSoketa_Inicijalizuj(&red, 0));
    RedSoketa_Oslobodi(&red);
    RedSoketa_Oslobodi(&red);
    PROVERI(RedSoketa_Inicijalizuj(&red, 1));
    RedSoketa_Oslobodi(&red);
    PROVERI(red.niz == nullptr);
    RedSoketa_Oslobodi(&red);
}

/// Pun red odbija upis, a posle prelaska kraja niza zadržava FIFO redosled.
TEST(RedSoketa_PunRedIPrelazakPrekoKraja)
{
    TestRed t;
    PROVERI(RedSoketa_Inicijalizuj(&t.red, 3));
    NovaVeza v;
    PROVERI_JEDNAKO(0, RedSoketa_Broj(&t.red));
    PROVERI(!RedSoketa_Uzmi(&t.red, &v));
    for (uint32_t i = 1; i <= 3; ++i) {
        v = Veza(i);
        PROVERI(RedSoketa_Stavi(&t.red, &v));
    }
    v = Veza(4);
    PROVERI(!RedSoketa_Stavi(&t.red, &v));
    PROVERI_JEDNAKO(3, RedSoketa_Broj(&t.red));
    ProveriVeze(&t.red, 1, 2);
    PROVERI_JEDNAKO(1, RedSoketa_Broj(&t.red));
    PROVERI(RedSoketa_Stavi(&t.red, &v));
    v = Veza(5);
    PROVERI(RedSoketa_Stavi(&t.red, &v));
    ProveriVeze(&t.red, 3, 5);
    PROVERI(!RedSoketa_Uzmi(&t.red, &v));
    PROVERI_JEDNAKO(0, RedSoketa_Broj(&t.red));
}

/// Zatvaranje sprečava upis i kad ima mesta, ali dopušta pražnjenje reda.
TEST(RedSoketa_PraznjenjePosleZatvaranja)
{
    TestRed t;
    PROVERI(RedSoketa_Inicijalizuj(&t.red, 3));
    NovaVeza v = Veza(1);
    PROVERI(RedSoketa_Stavi(&t.red, &v));
    v = Veza(2);
    PROVERI(RedSoketa_Stavi(&t.red, &v));
    RedSoketa_Zatvori(&t.red);
    PROVERI(!RedSoketa_Stavi(&t.red, &v));
    PROVERI_JEDNAKO(2, RedSoketa_Broj(&t.red));
    ProveriVeze(&t.red, 1, 2);
    PROVERI(!RedSoketa_Uzmi(&t.red, &v));
    PROVERI(!RedSoketa_Stavi(&t.red, &v));
}

namespace {

constexpr uint32_t BROJ_PROIZVODJACA = 4;
constexpr uint32_t VEZA_PO_PROIZVODJACU = 2000;

struct Proizvodjac {
    RedSoketa* red;
    uint32_t id;
    ULONGLONG rok;
};

/// Svaka nit upisuje sopstveni opseg brojeva i ponavlja isti upis ako je red pun.
DWORD WINAPI DodajVeze(void* parametar)
{
    const Proizvodjac* p = static_cast<Proizvodjac*>(parametar);
    uint32_t upisano = 0;
    while (upisano < VEZA_PO_PROIZVODJACU && GetTickCount64() < p->rok) {
        const NovaVeza v = Veza(p->id * VEZA_PO_PROIZVODJACU + upisano + 1);
        if (RedSoketa_Stavi(p->red, &v)) {
            ++upisano;
        } else {
            SwitchToThread();
        }
    }
    PROVERI_NIT(upisano == VEZA_PO_PROIZVODJACU);
    return 0;
}

/// Glavna nit proverava da svaki niz stiže redom, bez preskakanja i ponavljanja.
void ProveriRedosled(RedSoketa* red, ULONGLONG rok)
{
    uint32_t sledeci[BROJ_PROIZVODJACA] = {};
    for (uint32_t i = 0; i < BROJ_PROIZVODJACA * VEZA_PO_PROIZVODJACU; ++i) {
        NovaVeza v;
        while (!RedSoketa_Uzmi(red, &v)) {
            PROVERI(GetTickCount64() < rok);
            SwitchToThread();
        }
        PROVERI(v.id.broj != 0);
        const uint32_t id = (v.id.broj - 1) / VEZA_PO_PROIZVODJACU;
        const uint32_t redni_broj = (v.id.broj - 1) % VEZA_PO_PROIZVODJACU;
        PROVERI(id < BROJ_PROIZVODJACA);
        PROVERI_JEDNAKO(sledeci[id], redni_broj);
        ++sledeci[id];
    }
    for (uint32_t id = 0; id < BROJ_PROIZVODJACA; ++id) {
        PROVERI_JEDNAKO(VEZA_PO_PROIZVODJACU, sledeci[id]);
    }
}

}  // namespace

/// Zajednički rok ograničava ponavljanje i ako neku nit ne uspemo da pokrenemo.
TEST(RedSoketa_CetiriProizvodjacaJedanPotrosac)
{
    TestRed t;
    PROVERI(RedSoketa_Inicijalizuj(&t.red, 8));
    Proizvodjac podaci[BROJ_PROIZVODJACA] = {};
    HANDLE niti[BROJ_PROIZVODJACA] = {};
    const ULONGLONG rok = GetTickCount64() + 3000;
    uint32_t broj = 0;
    for (; broj < BROJ_PROIZVODJACA; ++broj) {
        podaci[broj] = {&t.red, broj, rok};
        niti[broj] = CreateThread(nullptr, 0, DodajVeze, &podaci[broj], 0, nullptr);
        if (niti[broj] == nullptr) {
            break;
        }
    }
    if (broj == BROJ_PROIZVODJACA) {
        ProveriRedosled(&t.red, rok);
    }
    for (uint32_t i = 0; i < broj; ++i) {
        WaitForSingleObject(niti[i], INFINITE);
        CloseHandle(niti[i]);
    }
    PROVERI_JEDNAKO(BROJ_PROIZVODJACA, broj);
    PROVERI_JEDNAKO(0, RedSoketa_Broj(&t.red));
}
