#include "platforma.h"

#include "karantin.h"
#include "konstante.h"
#include "test_okvir.h"

// Vreme se zadaje kao broj, pa testovi ne čekaju stvarne 2 s.
static const uint64_t T0 = 1000000;

/// Nov red je prazan, a dvostruko oslobađanje ostavlja praznu strukturu.
TEST(Karantin_InicijalizacijaIOslobadjanje)
{
    Karantin k;
    Karantin_Inicijalizuj(&k, Konst::KARANTIN_MS);
    PROVERI_JEDNAKO(0, Karantin_Broj(&k));
    PROVERI_JEDNAKO(0, Karantin_Ukupno(&k));
    PROVERI_JEDNAKO(0, Karantin_SkiniIstekle(&k, UINT64_MAX));
    PROVERI(Karantin_Dodaj(&k, 100, T0));

    Karantin_Oslobodi(&k);
    Karantin_Oslobodi(&k);
    PROVERI_JEDNAKO(0, Karantin_Broj(&k));
    PROVERI_JEDNAKO(0, Karantin_Ukupno(&k));
}

/// Iznos se oslobađa tek po isteku 2 s i to tačno jednom.
TEST(Karantin_OslobadjaJednomPoIsteku)
{
    Karantin k;
    Karantin_Inicijalizuj(&k, Konst::KARANTIN_MS);
    PROVERI(Karantin_Dodaj(&k, 60000, T0));
    PROVERI_JEDNAKO(60000, Karantin_Ukupno(&k));

    PROVERI_JEDNAKO(0, Karantin_SkiniIstekle(&k, T0));
    PROVERI_JEDNAKO(0, Karantin_SkiniIstekle(&k, T0 + 1999));
    PROVERI_JEDNAKO(60000, Karantin_Ukupno(&k));

    PROVERI_JEDNAKO(60000, Karantin_SkiniIstekle(&k, T0 + 2000));
    PROVERI_JEDNAKO(0, Karantin_SkiniIstekle(&k, T0 + 2000));
    PROVERI_JEDNAKO(0, Karantin_SkiniIstekle(&k, T0 + 100000));
    PROVERI_JEDNAKO(0, Karantin_Ukupno(&k));
    PROVERI_JEDNAKO(0, Karantin_Broj(&k));
    Karantin_Oslobodi(&k);
}

/// Zapisi ističu redom kojim su upisani, svaki po svom vremenu.
TEST(Karantin_RedosledUpisa)
{
    Karantin k;
    Karantin_Inicijalizuj(&k, Konst::KARANTIN_MS);
    PROVERI(Karantin_Dodaj(&k, 1, T0));
    PROVERI(Karantin_Dodaj(&k, 20, T0 + 500));
    PROVERI(Karantin_Dodaj(&k, 300, T0 + 1500));
    PROVERI_JEDNAKO(3, Karantin_Broj(&k));
    PROVERI_JEDNAKO(321, Karantin_Ukupno(&k));

    PROVERI_JEDNAKO(1, Karantin_SkiniIstekle(&k, T0 + 2000));
    PROVERI_JEDNAKO(320, Karantin_Ukupno(&k));
    PROVERI_JEDNAKO(20, Karantin_SkiniIstekle(&k, T0 + 2500));
    PROVERI_JEDNAKO(0, Karantin_SkiniIstekle(&k, T0 + 3499));
    PROVERI_JEDNAKO(300, Karantin_SkiniIstekle(&k, T0 + 3500));
    PROVERI_JEDNAKO(0, Karantin_Broj(&k));
    Karantin_Oslobodi(&k);
}

/// Ako TICK kasni, u jednom pozivu se oslobađaju svi istekli zapisi, a ostali čekaju.
TEST(Karantin_ViseIsteklihOdjednom)
{
    Karantin k;
    Karantin_Inicijalizuj(&k, Konst::KARANTIN_MS);
    for (uint32_t i = 0; i < 10; ++i) {
        PROVERI(Karantin_Dodaj(&k, 100, T0 + i * 100));
    }
    PROVERI_JEDNAKO(700, Karantin_SkiniIstekle(&k, T0 + 2650));
    PROVERI_JEDNAKO(3, Karantin_Broj(&k));
    PROVERI_JEDNAKO(300, Karantin_Ukupno(&k));
    Karantin_Oslobodi(&k);
}

/// Iznos 0 (klijent bez odobrene snage) ne pravi zapis.
TEST(Karantin_NultiIznos)
{
    Karantin k;
    Karantin_Inicijalizuj(&k, Konst::KARANTIN_MS);
    PROVERI(Karantin_Dodaj(&k, 0, T0));
    PROVERI_JEDNAKO(0, Karantin_Broj(&k));
    Karantin_Oslobodi(&k);
}

/// Zbir najvećih iznosa ne prelazi opseg, jer se računa u 64 bita.
TEST(Karantin_VelikiIznosi)
{
    Karantin k;
    Karantin_Inicijalizuj(&k, Konst::KARANTIN_MS);
    for (uint32_t i = 0; i < 4; ++i) {
        PROVERI(Karantin_Dodaj(&k, UINT32_MAX, T0));
    }
    const uint64_t zbir = 4ULL * UINT32_MAX;
    PROVERI(Karantin_Ukupno(&k) == zbir);
    PROVERI(Karantin_SkiniIstekle(&k, T0 + 2000) == zbir);
    Karantin_Oslobodi(&k);
}

/// Posle gubitka roditelja stari zapisi nestaju i kasnije se ne oduzimaju iz novog U.
TEST(Karantin_Praznjenje)
{
    Karantin k;
    Karantin_Inicijalizuj(&k, Konst::KARANTIN_MS);
    PROVERI(Karantin_Dodaj(&k, 500, T0));
    Karantin_Isprazni(&k);
    PROVERI_JEDNAKO(0, Karantin_Ukupno(&k));
    PROVERI_JEDNAKO(0, Karantin_SkiniIstekle(&k, T0 + 5000));

    PROVERI(Karantin_Dodaj(&k, 70, T0 + 6000));
    PROVERI_JEDNAKO(0, Karantin_SkiniIstekle(&k, T0 + 7999));
    PROVERI_JEDNAKO(70, Karantin_SkiniIstekle(&k, T0 + 8000));
    Karantin_Oslobodi(&k);
}

/// Ranije vreme od prethodnog upisa ne skraćuje karantin i ne kvari redosled.
TEST(Karantin_VremeUnazad)
{
    Karantin k;
    Karantin_Inicijalizuj(&k, Konst::KARANTIN_MS);
    PROVERI(Karantin_Dodaj(&k, 1, T0 + 100));
    PROVERI(Karantin_Dodaj(&k, 2, T0));
    PROVERI_JEDNAKO(0, Karantin_SkiniIstekle(&k, T0 + 2099));
    PROVERI_JEDNAKO(3, Karantin_SkiniIstekle(&k, T0 + 2100));
    Karantin_Oslobodi(&k);
}
