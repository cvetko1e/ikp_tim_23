#include "platforma.h"

#include "kruzni_bafer.h"
#include "test_okvir.h"

#include <string.h>

/// Nov bafer je prazan, a dvostruko oslobađanje ostavlja sva polja na nuli.
TEST(KruzniBafer_InicijalizacijaIOslobadjanje)
{
    KruzniBafer kb;
    PROVERI(KruzniBafer_Inicijalizuj(&kb, 5));
    PROVERI_JEDNAKO(0, KruzniBafer_Popunjeno(&kb));
    PROVERI_JEDNAKO(5, KruzniBafer_Slobodno(&kb));
    uint8_t bajt = 0;
    PROVERI_JEDNAKO(0, KruzniBafer_Procitaj(&kb, &bajt, 1));
    PROVERI_JEDNAKO(1, KruzniBafer_Upisi(&kb, &bajt, 1));

    KruzniBafer_Oslobodi(&kb);
    KruzniBafer_Oslobodi(&kb);
    PROVERI(kb.podaci == nullptr);
    PROVERI_JEDNAKO(0, kb.kapacitet);
    PROVERI_JEDNAKO(0, kb.pocetak);
    PROVERI_JEDNAKO(0, kb.popunjeno);
}

/// Neispravan kapacitet ostavlja praznu strukturu.
TEST(KruzniBafer_NultiKapacitet)
{
    KruzniBafer kb = {nullptr, 3, 1, 2};
    PROVERI(!KruzniBafer_Inicijalizuj(&kb, 0));
    PROVERI(kb.podaci == nullptr);
    PROVERI_JEDNAKO(0, kb.kapacitet);
    PROVERI_JEDNAKO(0, kb.pocetak);
    PROVERI_JEDNAKO(0, kb.popunjeno);
    KruzniBafer_Oslobodi(&kb);
}

/// Pun bafer odbija višak i čuva prethodno upisane bajtove.
TEST(KruzniBafer_DelimicanUpisICitanje)
{
    KruzniBafer kb;
    PROVERI(KruzniBafer_Inicijalizuj(&kb, 4));
    const uint8_t ulaz[] = {1, 2, 3, 4, 5, 6};
    PROVERI_JEDNAKO(0, KruzniBafer_Upisi(&kb, ulaz, 0));
    PROVERI_JEDNAKO(2, KruzniBafer_Upisi(&kb, ulaz, 2));
    PROVERI_JEDNAKO(2, KruzniBafer_Upisi(&kb, ulaz + 2, 4));
    PROVERI_JEDNAKO(0, KruzniBafer_Upisi(&kb, ulaz, 1));
    PROVERI_JEDNAKO(0, KruzniBafer_Slobodno(&kb));

    uint8_t izlaz[6] = {};
    PROVERI_JEDNAKO(4, KruzniBafer_Procitaj(&kb, izlaz, 6));
    PROVERI(memcmp(izlaz, ulaz, 4) == 0);
    PROVERI_JEDNAKO(0, izlaz[4]);
    PROVERI_JEDNAKO(0, KruzniBafer_Popunjeno(&kb));
    KruzniBafer_Oslobodi(&kb);
}

/// I upis i čitanje u jednom pozivu prelaze sa kraja niza na početak.
TEST(KruzniBafer_PrelazakPrekoKraja)
{
    KruzniBafer kb;
    PROVERI(KruzniBafer_Inicijalizuj(&kb, 7));
    const uint8_t ulaz[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9};
    PROVERI_JEDNAKO(5, KruzniBafer_Upisi(&kb, ulaz, 5));
    PROVERI_JEDNAKO(3, KruzniBafer_Preskoci(&kb, 3));
    PROVERI_JEDNAKO(5, KruzniBafer_Upisi(&kb, ulaz + 5, 5));

    uint8_t izlaz[7] = {};
    PROVERI_JEDNAKO(7, KruzniBafer_Procitaj(&kb, izlaz, 7));
    PROVERI(memcmp(izlaz, ulaz + 3, 7) == 0);
    PROVERI_JEDNAKO(7, KruzniBafer_Slobodno(&kb));
    KruzniBafer_Oslobodi(&kb);
}

/// Zaglavlje prelazi kraj niza, a telo poruke RELEASE stiže u dva dela.
TEST(KruzniBafer_ZaviriZaglavljeIDeloveTela)
{
    KruzniBafer kb;
    PROVERI(KruzniBafer_Inicijalizuj(&kb, 12));
    const uint8_t prethodno[10] = {};
    const uint8_t poruka[] = {0, 5, 0, 8, 1, 2, 3, 9, 0, 0, 1, 2};
    PROVERI_JEDNAKO(10, KruzniBafer_Upisi(&kb, prethodno, 10));
    PROVERI_JEDNAKO(2, KruzniBafer_Upisi(&kb, poruka, 2));
    PROVERI_JEDNAKO(10, KruzniBafer_Preskoci(&kb, 10));
    PROVERI_JEDNAKO(5, KruzniBafer_Upisi(&kb, poruka + 2, 5));

    uint8_t zaglavlje[4] = {};
    uint8_t telo[8] = {};
    PROVERI_JEDNAKO(4, KruzniBafer_Zaviri(&kb, 0, zaglavlje, 4));
    PROVERI(memcmp(zaglavlje, poruka, 4) == 0);
    PROVERI_JEDNAKO(3, KruzniBafer_Zaviri(&kb, 4, telo, 8));
    PROVERI_JEDNAKO(0, KruzniBafer_Zaviri(&kb, 7, telo, 1));
    PROVERI_JEDNAKO(0, KruzniBafer_Zaviri(&kb, UINT32_MAX, telo, 1));
    PROVERI_JEDNAKO(7, KruzniBafer_Popunjeno(&kb));
    PROVERI_JEDNAKO(5, KruzniBafer_Upisi(&kb, poruka + 7, 5));
    PROVERI_JEDNAKO(5, KruzniBafer_Zaviri(&kb, 7, telo + 3, 5));
    PROVERI(memcmp(telo, poruka + 4, 8) == 0);
    PROVERI_JEDNAKO(12, KruzniBafer_Preskoci(&kb, UINT32_MAX));
    PROVERI_JEDNAKO(0, KruzniBafer_Popunjeno(&kb));
    KruzniBafer_Oslobodi(&kb);
}

/// Direktan prijem popunjava prvo kraj, pa početak niza do nepročitanih bajtova.
TEST(KruzniBafer_SlobodanDeoIPotvrdiUpis)
{
    KruzniBafer kb;
    PROVERI(KruzniBafer_Inicijalizuj(&kb, 8));
    const uint8_t ulaz[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
    uint32_t duzina = 0;
    uint8_t* deo = KruzniBafer_SlobodanDeo(&kb, &duzina);
    PROVERI(deo == kb.podaci);
    PROVERI_JEDNAKO(8, duzina);
    memcpy(deo, ulaz, 6);
    KruzniBafer_PotvrdiUpis(&kb, 6);
    PROVERI_JEDNAKO(4, KruzniBafer_Preskoci(&kb, 4));

    deo = KruzniBafer_SlobodanDeo(&kb, &duzina);
    PROVERI(deo == kb.podaci + 6);
    PROVERI_JEDNAKO(2, duzina);
    memcpy(deo, ulaz + 6, duzina);
    KruzniBafer_PotvrdiUpis(&kb, duzina);
    deo = KruzniBafer_SlobodanDeo(&kb, &duzina);
    PROVERI(deo == kb.podaci);
    PROVERI_JEDNAKO(4, duzina);
    memcpy(deo, ulaz + 8, duzina);
    KruzniBafer_PotvrdiUpis(&kb, UINT32_MAX);
    PROVERI_JEDNAKO(8, KruzniBafer_Popunjeno(&kb));
    PROVERI(KruzniBafer_SlobodanDeo(&kb, &duzina) == nullptr);
    PROVERI_JEDNAKO(0, duzina);

    uint8_t izlaz[8] = {};
    PROVERI_JEDNAKO(8, KruzniBafer_Procitaj(&kb, izlaz, 8));
    PROVERI(memcmp(izlaz, ulaz + 4, 8) == 0);
    KruzniBafer_Oslobodi(&kb);
}

/// Pražnjenje čuva alokaciju i dozvoljava ponovni upis čak i za kapacitet jedan.
TEST(KruzniBafer_IsprazniCuvaAlokaciju)
{
    KruzniBafer kb;
    PROVERI(KruzniBafer_Inicijalizuj(&kb, 1));
    const uint8_t* podaci = kb.podaci;
    uint8_t bajt = 42;
    PROVERI_JEDNAKO(1, KruzniBafer_Upisi(&kb, &bajt, 1));
    KruzniBafer_Isprazni(&kb);
    PROVERI(kb.podaci == podaci);
    PROVERI_JEDNAKO(0, KruzniBafer_Popunjeno(&kb));
    PROVERI_JEDNAKO(1, KruzniBafer_Slobodno(&kb));
    PROVERI_JEDNAKO(1, KruzniBafer_Upisi(&kb, &bajt, 1));
    bajt = 0;
    PROVERI_JEDNAKO(1, KruzniBafer_Procitaj(&kb, &bajt, 1));
    PROVERI_JEDNAKO(42, bajt);
    KruzniBafer_Oslobodi(&kb);
}
