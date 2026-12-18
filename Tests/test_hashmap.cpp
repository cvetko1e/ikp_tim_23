#include "platforma.h"

#include "hashmap.h"
#include "test_okvir.h"

/// Primer vrednosti sa više polja, kao zapis u HM2 ili HM3.
struct Zapis {
    uint64_t rok_ms;
    uint32_t snaga;
    uint8_t  istekao;
};

static uint32_t* NadjiBroj(const HashMap* m, uint64_t kljuc)
{
    return static_cast<uint32_t*>(HashMap_Nadji(m, kljuc));
}

/// Popunjava `kljucevi` ključevima koji svi padaju u istu korpu mape sa 8 korpi.
static bool NapraviSudare(uint64_t* kljucevi, uint32_t koliko)
{
    HashMap m;
    if (!HashMap_Inicijalizuj(&m, sizeof(uint32_t), 8)) {
        return false;
    }
    uint32_t nadjeno = 0;
    for (uint64_t k = 1; nadjeno < koliko && k < 1000; ++k) {
        HashMap_Dodaj(&m, k, nullptr);
        if (m.korpe[0] != nullptr) {
            kljucevi[nadjeno++] = k;
        }
        HashMap_Ukloni(&m, k, nullptr);
    }
    HashMap_Oslobodi(&m);
    return nadjeno == koliko;
}

/// Nova mapa je prazna, a dvostruko oslobađanje ostavlja sva polja na nuli.
TEST(HashMap_InicijalizacijaIOslobadjanje)
{
    HashMap m;
    PROVERI(HashMap_Inicijalizuj(&m, sizeof(uint32_t), 9));
    PROVERI_JEDNAKO(16, m.broj_korpi);
    PROVERI_JEDNAKO(0, HashMap_Broj(&m));
    PROVERI(HashMap_Nadji(&m, 1) == nullptr);
    PROVERI(!HashMap_Ukloni(&m, 1, nullptr));
    PROVERI(HashMap_Dodaj(&m, 1, nullptr) != nullptr);

    HashMap_Oslobodi(&m);
    HashMap_Oslobodi(&m);
    PROVERI(m.korpe == nullptr);
    PROVERI_JEDNAKO(0, m.broj_korpi);
    PROVERI_JEDNAKO(0, m.broj);
    PROVERI_JEDNAKO(0, m.velicina_vrednosti);
}

/// Neispravni parametri ostavljaju praznu strukturu, a operacije nad njom su bezbedne.
TEST(HashMap_NeinicijalizovanaMapa)
{
    HashMap m;
    PROVERI(!HashMap_Inicijalizuj(&m, 0, 8));
    PROVERI(m.korpe == nullptr);
    PROVERI(!HashMap_Inicijalizuj(&m, sizeof(uint32_t), UINT32_MAX));
    PROVERI(m.korpe == nullptr);

    PROVERI(HashMap_Dodaj(&m, 1, nullptr) == nullptr);
    PROVERI(HashMap_Nadji(&m, 1) == nullptr);
    PROVERI(!HashMap_Ukloni(&m, 1, nullptr));
    HashMap_Isprazni(&m);
    PROVERI_JEDNAKO(0, HashMap_Broj(&m));
    HashMap_Oslobodi(&m);
}

/// Osnovni tok, uključujući krajnje vrednosti ključa.
TEST(HashMap_DodajNadjiUkloni)
{
    HashMap m;
    PROVERI(HashMap_Inicijalizuj(&m, sizeof(Zapis), 8));
    const uint64_t kljucevi[] = {0, 1, UINT64_MAX};
    for (uint32_t i = 0; i < 3; ++i) {
        const Zapis z = {UINT64_MAX - i, 1000 + i, static_cast<uint8_t>(i)};
        PROVERI(HashMap_Dodaj(&m, kljucevi[i], &z) != nullptr);
    }
    PROVERI_JEDNAKO(3, HashMap_Broj(&m));

    for (uint32_t i = 0; i < 3; ++i) {
        const Zapis* z = static_cast<const Zapis*>(HashMap_Nadji(&m, kljucevi[i]));
        PROVERI(z != nullptr);
        PROVERI(z->rok_ms == UINT64_MAX - i);
        PROVERI_JEDNAKO(1000 + i, z->snaga);
        PROVERI_JEDNAKO(i, z->istekao);
    }

    Zapis uklonjen = {};
    PROVERI(HashMap_Ukloni(&m, 1, &uklonjen));
    PROVERI_JEDNAKO(1001, uklonjen.snaga);
    PROVERI_JEDNAKO(2, HashMap_Broj(&m));
    PROVERI(HashMap_Nadji(&m, 1) == nullptr);

    uklonjen.snaga = 77;
    PROVERI(!HashMap_Ukloni(&m, 1, &uklonjen));
    PROVERI_JEDNAKO(77, uklonjen.snaga);
    PROVERI(HashMap_Nadji(&m, 0) != nullptr);
    PROVERI(HashMap_Nadji(&m, UINT64_MAX) != nullptr);
    HashMap_Oslobodi(&m);
}

/// Ponovljen ključ se odbija, a stara vrednost ostaje.
TEST(HashMap_PonovljenKljuc)
{
    HashMap m;
    PROVERI(HashMap_Inicijalizuj(&m, sizeof(uint32_t), 8));
    const uint32_t prva = 10;
    const uint32_t druga = 20;
    PROVERI(HashMap_Dodaj(&m, 5, &prva) != nullptr);
    PROVERI(HashMap_Dodaj(&m, 5, &druga) == nullptr);
    PROVERI_JEDNAKO(1, HashMap_Broj(&m));
    PROVERI_JEDNAKO(10, *NadjiBroj(&m, 5));

    PROVERI(HashMap_Ukloni(&m, 5, nullptr));
    PROVERI(HashMap_Dodaj(&m, 5, &druga) != nullptr);
    PROVERI_JEDNAKO(20, *NadjiBroj(&m, 5));
    HashMap_Oslobodi(&m);
}

/// Mapa čuva kopiju: izmena originala je ne menja, a izmena preko pokazivača ostaje upisana.
TEST(HashMap_VrednostSeKopira)
{
    HashMap m;
    PROVERI(HashMap_Inicijalizuj(&m, sizeof(uint32_t), 8));
    uint32_t original = 100;
    uint32_t* u_mapi = static_cast<uint32_t*>(HashMap_Dodaj(&m, 1, &original));
    PROVERI(u_mapi != nullptr);
    original = 999;
    PROVERI_JEDNAKO(100, *NadjiBroj(&m, 1));
    *u_mapi += 50;
    PROVERI_JEDNAKO(150, *NadjiBroj(&m, 1));

    PROVERI(HashMap_Dodaj(&m, 2, nullptr) != nullptr);
    PROVERI_JEDNAKO(0, *NadjiBroj(&m, 2));
    HashMap_Oslobodi(&m);
}

/// Pet ključeva u istoj korpi: uklanjanje iz sredine, sa početka i sa kraja liste.
TEST(HashMap_SudariUIstojKorpi)
{
    uint64_t k[5] = {};
    PROVERI(NapraviSudare(k, 5));
    HashMap m;
    PROVERI(HashMap_Inicijalizuj(&m, sizeof(uint32_t), 8));
    for (uint32_t i = 0; i < 5; ++i) {
        PROVERI(HashMap_Dodaj(&m, k[i], &i) != nullptr);
    }
    PROVERI_JEDNAKO(8, m.broj_korpi);
    uint32_t u_prvoj = 0;
    for (const HashMapCvor* c = m.korpe[0]; c != nullptr; c = c->sledeci) {
        ++u_prvoj;
    }
    PROVERI_JEDNAKO(5, u_prvoj);

    // Novi čvor ide na početak liste, pa je k[4] prvi, a k[0] poslednji.
    const uint32_t redosled[] = {2, 4, 0};
    for (uint32_t r = 0; r < 3; ++r) {
        uint32_t uklonjena = 0;
        PROVERI(HashMap_Ukloni(&m, k[redosled[r]], &uklonjena));
        PROVERI_JEDNAKO(redosled[r], uklonjena);
        PROVERI(HashMap_Nadji(&m, k[redosled[r]]) == nullptr);
    }
    PROVERI_JEDNAKO(2, HashMap_Broj(&m));
    PROVERI_JEDNAKO(1, *NadjiBroj(&m, k[1]));
    PROVERI_JEDNAKO(3, *NadjiBroj(&m, k[3]));
    HashMap_Oslobodi(&m);
}

/// Proširenje nastupa tek kada popunjenost pređe 0,75, a pokazivači na vrednosti i dalje važe.
TEST(HashMap_Prosirenje)
{
    HashMap m;
    PROVERI(HashMap_Inicijalizuj(&m, sizeof(uint32_t), 8));
    void* pre[7] = {};
    for (uint32_t i = 0; i < 6; ++i) {
        pre[i] = HashMap_Dodaj(&m, i, &i);
        PROVERI(pre[i] != nullptr);
    }
    PROVERI_JEDNAKO(8, m.broj_korpi);

    const uint32_t sedma = 6;
    pre[6] = HashMap_Dodaj(&m, 6, &sedma);
    PROVERI_JEDNAKO(16, m.broj_korpi);
    PROVERI_JEDNAKO(7, HashMap_Broj(&m));
    for (uint32_t i = 0; i < 7; ++i) {
        PROVERI(HashMap_Nadji(&m, i) == pre[i]);
        PROVERI_JEDNAKO(i, *NadjiBroj(&m, i));
    }
    HashMap_Oslobodi(&m);
}

/// 10.000 ključeva koji se razlikuju za 4, kao soketi na Windows-u.
TEST(HashMap_DesetHiljadaKljuceva)
{
    const uint32_t N = 10000;
    HashMap m;
    PROVERI(HashMap_Inicijalizuj(&m, sizeof(uint32_t), 8));
    for (uint32_t i = 0; i < N; ++i) {
        PROVERI(HashMap_Dodaj(&m, i * 4ULL, &i) != nullptr);
    }
    PROVERI_JEDNAKO(N, HashMap_Broj(&m));
    PROVERI_JEDNAKO(16384, m.broj_korpi);

    uint32_t najduza = 0;
    for (uint32_t i = 0; i < m.broj_korpi; ++i) {
        uint32_t duzina = 0;
        for (const HashMapCvor* c = m.korpe[i]; c != nullptr; c = c->sledeci) {
            ++duzina;
        }
        najduza = duzina > najduza ? duzina : najduza;
    }
    PROVERI(najduza <= 12);

    for (uint32_t i = 0; i < N; i += 2) {
        PROVERI(HashMap_Ukloni(&m, i * 4ULL, nullptr));
    }
    PROVERI_JEDNAKO(N / 2, HashMap_Broj(&m));
    for (uint32_t i = 0; i < N; ++i) {
        const uint32_t* v = NadjiBroj(&m, i * 4ULL);
        PROVERI((v != nullptr) == (i % 2 == 1));
        PROVERI(v == nullptr || *v == i);
    }
    HashMap_Oslobodi(&m);
}

/// Složeni ključ HM2: isti req_id kod dva klijenta i zamenjeni delovi su različiti ključevi.
TEST(HashMap_SlozeniKljuc)
{
    PROVERI(HashMap_SloziKljuc(0, 0) == 0);
    PROVERI(HashMap_SloziKljuc(1, 2) == 0x0000000100000002ULL);
    PROVERI(HashMap_SloziKljuc(UINT32_MAX, UINT32_MAX) == UINT64_MAX);

    HashMap m;
    PROVERI(HashMap_Inicijalizuj(&m, sizeof(uint32_t), 8));
    for (uint32_t klijent = 1; klijent <= 100; ++klijent) {
        for (uint32_t req_id = 1; req_id <= 100; ++req_id) {
            const uint32_t snaga = klijent * 1000 + req_id;
            PROVERI(HashMap_Dodaj(&m, HashMap_SloziKljuc(klijent, req_id), &snaga) != nullptr);
        }
    }
    PROVERI_JEDNAKO(10000, HashMap_Broj(&m));
    PROVERI_JEDNAKO(7009, *NadjiBroj(&m, HashMap_SloziKljuc(7, 9)));
    PROVERI_JEDNAKO(9007, *NadjiBroj(&m, HashMap_SloziKljuc(9, 7)));

    PROVERI(HashMap_Ukloni(&m, HashMap_SloziKljuc(7, 9), nullptr));
    PROVERI(HashMap_Nadji(&m, HashMap_SloziKljuc(7, 9)) == nullptr);
    PROVERI(HashMap_Nadji(&m, HashMap_SloziKljuc(8, 9)) != nullptr);
    HashMap_Oslobodi(&m);
}

/// Ispražnjena mapa zadržava korpe i može ponovo da se koristi.
TEST(HashMap_Praznjenje)
{
    HashMap m;
    PROVERI(HashMap_Inicijalizuj(&m, sizeof(uint32_t), 8));
    for (uint32_t i = 0; i < 100; ++i) {
        PROVERI(HashMap_Dodaj(&m, i, &i) != nullptr);
    }
    const uint32_t korpi = m.broj_korpi;
    HashMap_Isprazni(&m);
    PROVERI_JEDNAKO(0, HashMap_Broj(&m));
    PROVERI_JEDNAKO(korpi, m.broj_korpi);
    for (uint32_t i = 0; i < 100; ++i) {
        PROVERI(HashMap_Nadji(&m, i) == nullptr);
    }

    const uint32_t nova = 5;
    PROVERI(HashMap_Dodaj(&m, 1, &nova) != nullptr);
    PROVERI_JEDNAKO(5, *NadjiBroj(&m, 1));
    HashMap_Oslobodi(&m);
}

/// Kontekst za obilazak: uklanja odobrenja jednog klijenta i sabira njihovu snagu.
struct UklanjanjeKlijenta {
    uint32_t klijent;
    uint32_t poseceno;
    uint64_t uklonjena_snaga;
};

static HashMapAkcija UkloniKlijenta(uint64_t kljuc, void* vrednost, void* kontekst)
{
    UklanjanjeKlijenta* u = static_cast<UklanjanjeKlijenta*>(kontekst);
    ++u->poseceno;
    if (static_cast<uint32_t>(kljuc >> 32) != u->klijent) {
        return HashMapAkcija::ZADRZI;
    }
    u->uklonjena_snaga += *static_cast<uint32_t*>(vrednost);
    return HashMapAkcija::UKLONI;
}

/// Prekid veze: obilazak posećuje svaki element jednom i uklanja samo odobrenja tog klijenta.
TEST(HashMap_ObilazakSaUklanjanjem)
{
    HashMap m;
    PROVERI(HashMap_Inicijalizuj(&m, sizeof(uint32_t), 8));
    const uint32_t snaga = 50;
    for (uint32_t klijent = 1; klijent <= 3; ++klijent) {
        for (uint32_t req_id = 1; req_id <= 40; ++req_id) {
            PROVERI(HashMap_Dodaj(&m, HashMap_SloziKljuc(klijent, req_id), &snaga) != nullptr);
        }
    }

    UklanjanjeKlijenta u = {2, 0, 0};
    HashMap_Obidji(&m, UkloniKlijenta, &u);
    PROVERI_JEDNAKO(120, u.poseceno);
    PROVERI_JEDNAKO(40 * 50, u.uklonjena_snaga);
    PROVERI_JEDNAKO(80, HashMap_Broj(&m));
    for (uint32_t req_id = 1; req_id <= 40; ++req_id) {
        PROVERI(HashMap_Nadji(&m, HashMap_SloziKljuc(1, req_id)) != nullptr);
        PROVERI(HashMap_Nadji(&m, HashMap_SloziKljuc(2, req_id)) == nullptr);
        PROVERI(HashMap_Nadji(&m, HashMap_SloziKljuc(3, req_id)) != nullptr);
    }

    u = {2, 0, 0};
    HashMap_Obidji(&m, UkloniKlijenta, &u);
    PROVERI_JEDNAKO(80, u.poseceno);
    PROVERI_JEDNAKO(0, u.uklonjena_snaga);
    HashMap_Oslobodi(&m);
}

/// 100.000 pseudoslučajnih operacija daje isto stanje kao običan niz indeksiran ključem.
TEST(HashMap_PoredjenjeSaNizom)
{
    const uint32_t KLJUCEVA = 500;
    static bool     postoji[KLJUCEVA];
    static uint32_t ocekivano[KLJUCEVA];
    for (uint32_t i = 0; i < KLJUCEVA; ++i) {
        postoji[i] = false;
        ocekivano[i] = 0;
    }

    HashMap m;
    PROVERI(HashMap_Inicijalizuj(&m, sizeof(uint32_t), 8));
    uint32_t broj = 0;
    uint32_t x = 2463534242U;  // xorshift32 sa stalnim početkom: test je ponovljiv
    for (uint32_t korak = 0; korak < 100000; ++korak) {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        const uint32_t k = (x >> 8) % KLJUCEVA;
        if ((x & 1) != 0) {
            const bool dodat = HashMap_Dodaj(&m, k, &korak) != nullptr;
            PROVERI(dodat == !postoji[k]);
            if (dodat) {
                postoji[k] = true;
                ocekivano[k] = korak;
                ++broj;
            }
        } else {
            uint32_t uklonjena = 0;
            const bool uklonjen = HashMap_Ukloni(&m, k, &uklonjena);
            PROVERI(uklonjen == postoji[k]);
            if (uklonjen) {
                PROVERI_JEDNAKO(ocekivano[k], uklonjena);
                postoji[k] = false;
                --broj;
            }
        }
        PROVERI_JEDNAKO(broj, HashMap_Broj(&m));
    }
    for (uint32_t k = 0; k < KLJUCEVA; ++k) {
        const uint32_t* v = NadjiBroj(&m, k);
        PROVERI((v != nullptr) == postoji[k]);
        PROVERI(v == nullptr || *v == ocekivano[k]);
    }
    HashMap_Oslobodi(&m);
}
