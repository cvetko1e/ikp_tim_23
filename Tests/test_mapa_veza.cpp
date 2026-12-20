/**
 * @file test_mapa_veza.cpp
 * Testovi mape soket → veza (K8): početne korpe, dodavanje i uklanjanje, 64-bitni ključevi,
 * 10.000 soketa uz proširenje i kolizije u istoj korpi.
 */

#include "mapa_veza.h"
#include "test_okvir.h"

namespace {

struct TestMapa {
    MapaVeza m = {};

    /// Oslobađa mapu i kada provera prekine test.
    ~TestMapa() { MapaVeza_Oslobodi(&m); }
};

/// Daje bliske vrednosti soketa deljive sa četiri.
SOCKET Soket(uint32_t i)
{
    return static_cast<SOCKET>(0x100 + 4 * i);
}

}  // namespace

/// Proverava najmanji broj korpi i zaokruživanje na stepen dvojke.
TEST(MapaVeza_PocetneKorpe)
{
    const uint32_t zahtev[] = {0, 5, 8, 100};
    const uint32_t ocekivano[] = {8, 8, 8, 128};
    for (uint32_t i = 0; i < 4; ++i) {
        TestMapa t;
        PROVERI(MapaVeza_Inicijalizuj(&t.m, zahtev[i]));
        PROVERI(t.m.mapa.korpe != nullptr);
        PROVERI_JEDNAKO(ocekivano[i], t.m.mapa.broj_korpi);
        PROVERI_JEDNAKO(sizeof(void*), t.m.mapa.velicina_vrednosti);
        PROVERI_JEDNAKO(0, MapaVeza_Broj(&t.m));
    }
}

/// Neuspešna inicijalizacija ostavlja mapu spremnu za novi pokušaj.
TEST(MapaVeza_BezKorpi)
{
    TestMapa t;
    int v = 1;
    PROVERI(!MapaVeza_Inicijalizuj(&t.m, UINT32_MAX));
    PROVERI(!MapaVeza_Dodaj(&t.m, 4, &v));
    PROVERI(t.m.mapa.korpe == nullptr);
    PROVERI_JEDNAKO(0, t.m.mapa.broj_korpi);
    PROVERI_JEDNAKO(0, MapaVeza_Broj(&t.m));
    PROVERI(MapaVeza_Nadji(&t.m, 4) == nullptr);
    PROVERI(MapaVeza_Ukloni(&t.m, 4) == nullptr);
    MapaVeza_Oslobodi(&t.m);

    PROVERI(MapaVeza_Inicijalizuj(&t.m, 8));
    PROVERI(MapaVeza_Dodaj(&t.m, 4, &v));
    PROVERI_JEDNAKO(8, t.m.mapa.broj_korpi);
    PROVERI(MapaVeza_Nadji(&t.m, 4) == &v);
}

/// Duplikat, prazna vrednost i uklanjanje nepoznatog ključa ne menjaju mapu.
TEST(MapaVeza_DodavanjeIUklanjanje)
{
    TestMapa t;
    MapaVeza* m = &t.m;
    int a = 1;
    int b = 2;
    PROVERI(MapaVeza_Inicijalizuj(m, 8));
    PROVERI(MapaVeza_Dodaj(m, 4, &a));
    PROVERI(!MapaVeza_Dodaj(m, 4, &b));
    PROVERI(!MapaVeza_Dodaj(m, 8, nullptr));
    PROVERI(MapaVeza_Ukloni(m, 8) == nullptr);
    PROVERI(MapaVeza_Nadji(m, 4) == &a);
    PROVERI_JEDNAKO(1, MapaVeza_Broj(m));
    PROVERI(MapaVeza_Ukloni(m, 4) == &a);
    PROVERI(MapaVeza_Nadji(m, 4) == nullptr);
    PROVERI_JEDNAKO(0, MapaVeza_Broj(m));
    MapaVeza_Oslobodi(m);
    MapaVeza_Oslobodi(m);
    PROVERI(m->mapa.korpe == nullptr);
    PROVERI_JEDNAKO(0, m->mapa.broj_korpi);
}

/// Ključevi sa istih donjih 32 bita moraju biti različiti.
TEST(MapaVeza_VisokiBitovi)
{
    TestMapa t;
    int v[3] = {};
    const SOCKET a = static_cast<SOCKET>(0x100000004ULL);
    const SOCKET b = static_cast<SOCKET>(0x8000000100000004ULL);
    PROVERI(MapaVeza_Inicijalizuj(&t.m, 8));
    PROVERI(MapaVeza_Dodaj(&t.m, 4, &v[0]));
    PROVERI(MapaVeza_Dodaj(&t.m, a, &v[1]));
    PROVERI(MapaVeza_Dodaj(&t.m, b, &v[2]));
    PROVERI(MapaVeza_Ukloni(&t.m, a) == &v[1]);
    PROVERI(MapaVeza_Nadji(&t.m, 4) == &v[0]);
    PROVERI(MapaVeza_Nadji(&t.m, b) == &v[2]);
    MapaVeza_Oslobodi(&t.m);
    MapaVeza_Oslobodi(&t.m);
    PROVERI_JEDNAKO(0, MapaVeza_Broj(&t.m));
}

/// Proverava prag svakog proširenja i preostale parove posle brisanja parnih ključeva.
TEST(MapaVeza_DesetHiljadaSoketa)
{
    TestMapa t;
    MapaVeza* m = &t.m;
    static int vrednosti[10000] = {};
    PROVERI(MapaVeza_Inicijalizuj(m, 8));
    uint32_t korpi = 8;
    for (uint32_t i = 0; i < 10000; ++i) {
        PROVERI(MapaVeza_Dodaj(m, Soket(i), &vrednosti[i]));
        PROVERI_JEDNAKO(i + 1, MapaVeza_Broj(m));
        if ((i + 1) * 4 > korpi * 3) {
            korpi *= 2;
        }
        PROVERI_JEDNAKO(korpi, m->mapa.broj_korpi);
    }
    for (uint32_t i = 0; i < 10000; ++i) {
        PROVERI(MapaVeza_Nadji(m, Soket(i)) == &vrednosti[i]);
    }
    for (uint32_t i = 0; i < 10000; i += 2) {
        PROVERI(MapaVeza_Ukloni(m, Soket(i)) == &vrednosti[i]);
        PROVERI_JEDNAKO(9999 - i / 2, MapaVeza_Broj(m));
    }
    for (uint32_t i = 0; i < 10000; ++i) {
        PROVERI(MapaVeza_Nadji(m, Soket(i)) == (i % 2 == 0 ? nullptr : &vrednosti[i]));
    }
}

/// Zadržava samo ključeve iz prve korpe i uklanja glavu, sredinu i kraj lanca.
TEST(MapaVeza_Kolizije)
{
    TestMapa t;
    MapaVeza* m = &t.m;
    int v[5] = {};
    PROVERI(MapaVeza_Inicijalizuj(m, 8));
    // A1 umeće na početak lanca. Pet elemenata ne pokreće proširenje sa osam korpi.
    for (uint32_t i = 0; i < 512 && MapaVeza_Broj(m) < 5; ++i) {
        int* vrednost = &v[MapaVeza_Broj(m)];
        PROVERI(MapaVeza_Dodaj(m, Soket(i), vrednost));
        const HashMapCvor* prvi = m->mapa.korpe[0];
        if (prvi == nullptr || prvi->kljuc != Soket(i)) {
            PROVERI(MapaVeza_Ukloni(m, Soket(i)) == vrednost);
        }
    }
    PROVERI_JEDNAKO(5, MapaVeza_Broj(m));
    SOCKET kljucevi[5] = {};
    const HashMapCvor* c = m->mapa.korpe[0];
    for (uint32_t i = 0; i < 5; ++i) {
        PROVERI(c != nullptr);
        kljucevi[i] = static_cast<SOCKET>(c->kljuc);
        c = c->sledeci;
    }
    PROVERI(c == nullptr);
    PROVERI(MapaVeza_Ukloni(m, kljucevi[0]) == &v[4]);
    PROVERI(MapaVeza_Ukloni(m, kljucevi[2]) == &v[2]);
    PROVERI(MapaVeza_Ukloni(m, kljucevi[4]) == &v[0]);
    PROVERI(MapaVeza_Nadji(m, kljucevi[1]) == &v[3]);
    PROVERI(MapaVeza_Nadji(m, kljucevi[3]) == &v[1]);
    PROVERI_JEDNAKO(2, MapaVeza_Broj(m));
}
