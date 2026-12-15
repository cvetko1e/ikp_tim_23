#pragma once
/**
 * @file test_okvir.h
 * Mali test okvir bez STL-a (K1). Test se piše ovako i sam se registruje:
 *
 *     TEST(KruzniBafer_PrazanPosleInicijalizacije)
 *     {
 *         ...
 *         PROVERI(uslov);
 *         PROVERI_JEDNAKO(ocekivano, dobijeno);
 *     }
 *
 * PROVERI i PROVERI_JEDNAKO prekidaju test (return) pri prvoj neispunjenoj proveri.
 * U pomoćnim nitima koristiti PROVERI_NIT: samo beleži neuspeh, jer return iz niti ne
 * prekida test. Imena testova počinju imenom modula, npr. Red_..., Protokol_...
 */

typedef void (*TestFunkcija)();

/// Čvor jednostruko spregnute liste registrovanih testova. Pravi ga makro TEST.
struct TestRegistracija {
    const char*       ime;
    TestFunkcija      funkcija;
    const char*       fajl;
    TestRegistracija* sledeci;

    TestRegistracija(const char* ime_testa, TestFunkcija f, const char* fajl_testa);
};

/// Beleži neuspeh tekućeg testa. Bezbedno je zvati iz više niti.
void TestOkvir_Neuspeh(const char* fajl, int linija, const char* izraz);

/// Beleži neuspeh poređenja dva broja.
void TestOkvir_NeuspehBrojevi(const char* fajl, int linija, const char* izraz,
                              long long ocekivano, long long dobijeno);

/// Pokreće sve testove čije ime počinje sa `prefiks` (nullptr = sve). Vraća broj palih testova.
int TestOkvir_PokreniSve(const char* prefiks);

#define TEST(ime)                                                       \
    static void ime();                                                  \
    static TestRegistracija registracija_##ime(#ime, ime, __FILE__);    \
    static void ime()

#define PROVERI(uslov)                                                  \
    do {                                                                \
        if (!(uslov)) {                                                 \
            TestOkvir_Neuspeh(__FILE__, __LINE__, #uslov);              \
            return;                                                     \
        }                                                               \
    } while (0)

#define PROVERI_JEDNAKO(ocekivano, dobijeno)                                            \
    do {                                                                                \
        const long long o_ = static_cast<long long>(ocekivano);                         \
        const long long d_ = static_cast<long long>(dobijeno);                          \
        if (o_ != d_) {                                                                 \
            TestOkvir_NeuspehBrojevi(__FILE__, __LINE__, #dobijeno, o_, d_);            \
            return;                                                                     \
        }                                                                               \
    } while (0)

#define PROVERI_NIT(uslov)                                              \
    do {                                                                \
        if (!(uslov)) {                                                 \
            TestOkvir_Neuspeh(__FILE__, __LINE__, #uslov);              \
        }                                                               \
    } while (0)
