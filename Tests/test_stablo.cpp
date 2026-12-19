#include "platforma.h"

#include "konstante.h"
#include "stablo.h"
#include "test_okvir.h"

#include <stdlib.h>
#include <string.h>

// Vreme se zadaje kao broj, pa testovi ne čekaju stvarne sekunde.
static const uint64_t T0 = 1000000;

/// STATUS sa vrednostima izvedenim iz id-ja, da se vidi čiji su podaci u čvoru.
static TeloStatus Status(uint32_t id, uint32_t parent_id)
{
    TeloStatus t = {};
    t.id = id;
    t.parent_id = parent_id;
    t.B = id * 100000;
    t.H = id * 1000;
    return t;
}

static bool Azuriraj(Stablo* s, uint32_t id, uint32_t parent_id, uint64_t sada_ms)
{
    const TeloStatus t = Status(id, parent_id);
    return Stablo_Azuriraj(s, &t, sada_ms);
}

/// Da li su deca čvora tačno data, tim redom, i da li svako pokazuje na njega kao roditelja.
static bool Deca(const Stablo* s, uint32_t id, const uint32_t* ocekivana, uint32_t n)
{
    const StabloCvor* roditelj = Stablo_Nadji(s, id);
    if (roditelj == nullptr) {
        return false;
    }
    const StabloCvor* dete = roditelj->prvo_dete;
    for (uint32_t i = 0; i < n; ++i) {
        if (dete == nullptr || dete->id != ocekivana[i] || dete->roditelj != roditelj) {
            return false;
        }
        dete = dete->sledeci_brat;
    }
    return dete == nullptr;
}

/// Stablo iz projektnog zadatka: koren 1, regioni 2 i 3, podregion 4 ispod regiona 3.
static bool NapraviPrimer(Stablo* s)
{
    return Stablo_Inicijalizuj(s) && Azuriraj(s, 1, 0, T0) && Azuriraj(s, 2, 1, T0) &&
           Azuriraj(s, 3, 1, T0) && Azuriraj(s, 4, 3, T0);
}

static bool PrimerIspravan(const Stablo* s)
{
    const uint32_t ispod_izvora[] = {1};
    const uint32_t ispod_korena[] = {2, 3};
    const uint32_t ispod_regiona[] = {4};
    return Stablo_Broj(s) == 4 && Deca(s, 0, ispod_izvora, 1) && Deca(s, 1, ispod_korena, 2) &&
           Deca(s, 2, nullptr, 0) && Deca(s, 3, ispod_regiona, 1) && Deca(s, 4, nullptr, 0);
}

/// Novo stablo ima samo Izvor, a dvostruko oslobađanje je bezbedno.
TEST(Stablo_InicijalizacijaIOslobadjanje)
{
    Stablo s;
    PROVERI(Stablo_Inicijalizuj(&s));
    PROVERI_JEDNAKO(0, Stablo_Broj(&s));
    PROVERI(Stablo_Nadji(&s, 0) != nullptr);
    PROVERI(Stablo_Nadji(&s, 1) == nullptr);
    char tekst[8] = "xxx";
    PROVERI_JEDNAKO(0, Stablo_Prikaz(&s, T0, tekst, sizeof(tekst)));
    PROVERI_JEDNAKO(0, strlen(tekst));

    Stablo_Oslobodi(&s);
    Stablo_Oslobodi(&s);
    PROVERI(s.izvor == nullptr);
    PROVERI_JEDNAKO(0, Stablo_Broj(&s));
    PROVERI(!Azuriraj(&s, 1, 0, T0));
    PROVERI_JEDNAKO(0, Stablo_Prikaz(&s, T0, nullptr, 0));
}

/// Statusi stižu od korena naniže.
TEST(Stablo_RedosledOdKorena)
{
    Stablo s;
    PROVERI(NapraviPrimer(&s));
    PROVERI(PrimerIspravan(&s));
    PROVERI_JEDNAKO(400000, Stablo_Nadji(&s, 4)->status.B);
    Stablo_Oslobodi(&s);
}

/// STATUS deteta pre roditelja: isti rezultat i kada statusi stižu obrnutim redom.
TEST(Stablo_DetePreRoditelja)
{
    Stablo s;
    PROVERI(Stablo_Inicijalizuj(&s));
    PROVERI(Azuriraj(&s, 4, 3, T0));
    PROVERI_JEDNAKO(2, Stablo_Broj(&s));
    const uint32_t privremeno[] = {3};
    const uint32_t dete[] = {4};
    PROVERI(Deca(&s, 0, privremeno, 1));
    PROVERI(Deca(&s, 3, dete, 1));
    PROVERI(!Stablo_Nadji(&s, 3)->ima_status);
    PROVERI(!StabloCvor_Dostupan(Stablo_Nadji(&s, 3), T0));
    // Vreme manje od 3 s: čvor bez STATUS-a je nedostupan i odmah posle paljenja računara.
    PROVERI(!StabloCvor_Dostupan(Stablo_Nadji(&s, 3), 1000));

    PROVERI(Azuriraj(&s, 3, 1, T0));
    PROVERI(Azuriraj(&s, 2, 1, T0));
    PROVERI(Azuriraj(&s, 1, 0, T0));
    PROVERI(PrimerIspravan(&s));
    for (uint32_t id = 1; id <= 4; ++id) {
        PROVERI(Stablo_Nadji(&s, id)->ima_status);
    }
    Stablo_Oslobodi(&s);
}

/// Ponovljen STATUS osvežava vrednosti i vreme, ali ne pravi duplikat.
TEST(Stablo_PonovljenStatus)
{
    Stablo s;
    PROVERI(NapraviPrimer(&s));
    const StabloCvor* pre = Stablo_Nadji(&s, 4);
    for (uint32_t i = 1; i <= 100; ++i) {
        TeloStatus t = Status(4, 3);
        t.U = i;
        PROVERI(Stablo_Azuriraj(&s, &t, T0 + i));
    }
    PROVERI(PrimerIspravan(&s));
    PROVERI(Stablo_Nadji(&s, 4) == pre);
    PROVERI_JEDNAKO(100, pre->status.U);
    PROVERI(pre->vreme_statusa_ms == T0 + 100);
    Stablo_Oslobodi(&s);
}

/// Čvor je nedostupan posle više od 3 s bez STATUS-a, a sledeći STATUS ga vraća.
TEST(Stablo_DostupnostIPovratak)
{
    Stablo s;
    PROVERI(NapraviPrimer(&s));
    const StabloCvor* c = Stablo_Nadji(&s, 4);
    PROVERI(StabloCvor_Dostupan(c, T0));
    PROVERI(StabloCvor_Dostupan(c, T0 + 3000));
    PROVERI(!StabloCvor_Dostupan(c, T0 + 3001));
    PROVERI(StabloCvor_Dostupan(c, T0 - 5));

    PROVERI(Azuriraj(&s, 4, 3, T0 + 9000));
    PROVERI(StabloCvor_Dostupan(c, T0 + 9000));
    PROVERI(!StabloCvor_Dostupan(Stablo_Nadji(&s, 3), T0 + 9000));
    PROVERI(PrimerIspravan(&s));
    Stablo_Oslobodi(&s);
}

/// Čvor koji se vrati ispod drugog roditelja premešta se sa celim podstablom.
TEST(Stablo_PromenaRoditelja)
{
    Stablo s;
    PROVERI(NapraviPrimer(&s));
    PROVERI(Azuriraj(&s, 3, 2, T0 + 1000));
    const uint32_t ispod_korena[] = {2};
    const uint32_t ispod_dva[] = {3};
    const uint32_t ispod_tri[] = {4};
    PROVERI(Deca(&s, 1, ispod_korena, 1));
    PROVERI(Deca(&s, 2, ispod_dva, 1));
    PROVERI(Deca(&s, 3, ispod_tri, 1));
    PROVERI_JEDNAKO(4, Stablo_Broj(&s));

    PROVERI(Azuriraj(&s, 3, 1, T0 + 2000));
    PROVERI(PrimerIspravan(&s));

    // Čvor 2 je prvi u listi: posle njegovog odlaska brat iza njega ostaje na svom mestu.
    PROVERI(Azuriraj(&s, 2, 3, T0 + 3000));
    const uint32_t preostali_brat[] = {3};
    const uint32_t ispod_tri_dva[] = {2, 4};
    PROVERI(Deca(&s, 1, preostali_brat, 1));
    PROVERI(Deca(&s, 3, ispod_tri_dva, 2));
    Stablo_Oslobodi(&s);
}

/// Zamena mesta roditelja i deteta nikad ne pravi krug, ni između dva STATUS-a.
TEST(Stablo_ZamenaRoditeljaIDeteta)
{
    Stablo s;
    PROVERI(NapraviPrimer(&s));
    PROVERI(Azuriraj(&s, 3, 4, T0));  // 3 je sada ispod 4, a 4 još nije javio novi položaj
    const uint32_t ispod_izvora[] = {1, 4};
    const uint32_t ispod_cetiri[] = {3};
    PROVERI(Deca(&s, 0, ispod_izvora, 2));
    PROVERI(Deca(&s, 4, ispod_cetiri, 1));
    PROVERI(Deca(&s, 3, nullptr, 0));

    PROVERI(Azuriraj(&s, 4, 1, T0));
    const uint32_t ispod_korena[] = {2, 4};
    PROVERI(Deca(&s, 1, ispod_korena, 2));
    PROVERI(Deca(&s, 4, ispod_cetiri, 1));
    PROVERI_JEDNAKO(4, Stablo_Broj(&s));
    Stablo_Oslobodi(&s);
}

/// Čvor sklonjen zbog kruga vraća se na mesto i kada krug ukloni STATUS nekog drugog čvora.
TEST(Stablo_OporavakPoslePrivremenogKruga)
{
    Stablo s;
    PROVERI(Stablo_Inicijalizuj(&s));
    for (uint32_t id = 1; id <= 4; ++id) {
        PROVERI(Azuriraj(&s, id, id - 1, T0));
    }

    // Novi raspored je 0 - 1 - 3 - 4 - 2. Posle STATUS-a čvora 2 krug je 2 - 4 - 3 - 2.
    PROVERI(Azuriraj(&s, 1, 0, T0 + 1000));
    PROVERI(Azuriraj(&s, 4, 3, T0 + 1000));
    PROVERI(Azuriraj(&s, 2, 4, T0 + 2000));
    const uint32_t ispod_izvora[] = {1, 4};
    const uint32_t jedan[] = {1};
    const uint32_t dva[] = {2};
    const uint32_t tri[] = {3};
    const uint32_t cetiri[] = {4};
    PROVERI(Deca(&s, 0, ispod_izvora, 2));
    PROVERI(Deca(&s, 4, dva, 1));
    PROVERI(Deca(&s, 2, tri, 1));

    PROVERI(Azuriraj(&s, 3, 1, T0 + 2000));
    PROVERI(Deca(&s, 0, jedan, 1));
    PROVERI(Deca(&s, 1, tri, 1));
    PROVERI(Deca(&s, 3, cetiri, 1));
    PROVERI(Deca(&s, 4, dva, 1));
    PROVERI(Deca(&s, 2, nullptr, 0));
    PROVERI(Stablo_Nadji(&s, 4)->vreme_statusa_ms == T0 + 1000);

    // Čvor koji sam pređe ispod Izvora nije odvojen zbog kruga, pa tu i ostaje.
    PROVERI(Azuriraj(&s, 3, 0, T0 + 3000));
    const uint32_t jedan_tri[] = {1, 3};
    PROVERI(Deca(&s, 0, jedan_tri, 2));
    PROVERI(Deca(&s, 1, nullptr, 0));
    PROVERI(Deca(&s, 3, cetiri, 1));
    Stablo_Oslobodi(&s);
}

/// STATUS Izvora i STATUS čvora koji je sam sebi roditelj ne menjaju stablo.
TEST(Stablo_NeispravanStatus)
{
    Stablo s;
    PROVERI(NapraviPrimer(&s));
    PROVERI(!Azuriraj(&s, 0, 1, T0));
    PROVERI(!Azuriraj(&s, 0, 0, T0));
    PROVERI(!Azuriraj(&s, 3, 3, T0 + 50));
    PROVERI(!Azuriraj(&s, 9, 9, T0));
    PROVERI(PrimerIspravan(&s));
    PROVERI(Stablo_Nadji(&s, 3)->vreme_statusa_ms == T0);
    Stablo_Oslobodi(&s);
}

/// Deca su sortirana po id-ju bez obzira na redosled dolaska.
TEST(Stablo_DecaSortirana)
{
    Stablo s;
    PROVERI(Stablo_Inicijalizuj(&s));
    const uint32_t dolazak[] = {7, 3, 9, 5};
    for (uint32_t i = 0; i < 4; ++i) {
        PROVERI(Azuriraj(&s, dolazak[i], 1, T0));
    }
    const uint32_t sortirano[] = {3, 5, 7, 9};
    PROVERI(Deca(&s, 1, sortirano, 4));
    Stablo_Oslobodi(&s);
}

/// Prikaz: uvlačenje po dubini, kW i oznake za nedostupan čvor i čvor bez STATUS-a.
TEST(Stablo_PrikazTeksta)
{
    Stablo s;
    PROVERI(Stablo_Inicijalizuj(&s));
    TeloStatus t = {1, 0, 300000, 150500, 100001, 20, 0, 0, 2};
    PROVERI(Stablo_Azuriraj(&s, &t, T0 + 5000));
    t = {2, 1, 100000, 50000, 50000, 0, 0, 50, 0};
    PROVERI(Stablo_Azuriraj(&s, &t, T0));
    t = {4, 3, 80000, 0, 0, 0, 0, 7, 0};
    PROVERI(Stablo_Azuriraj(&s, &t, T0 + 5000));

    const char* ocekivano =
        "  Agregator 1: B=300.000 H=150.500 U=100.001 R=0.020 W=0.000 kW, uredjaja 0, dece 2\n"
        "    Agregator 2: B=100.000 H=50.000 U=50.000 R=0.000 W=0.000 kW, uredjaja 50, dece 0"
        " [NEDOSTUPAN, STATUS pre 5 s]\n"
        "  Agregator 3: [CEKA PRVI STATUS]\n"
        "    Agregator 4: B=80.000 H=0.000 U=0.000 R=0.000 W=0.000 kW, uredjaja 7, dece 0\n";
    char tekst[1024];
    const size_t duzina = Stablo_Prikaz(&s, T0 + 5000, tekst, sizeof(tekst));
    PROVERI_JEDNAKO(strlen(ocekivano), duzina);
    PROVERI(strcmp(ocekivano, tekst) == 0);

    // Kada ne staje, tekst je skraćen i završen nulom, a dužina je i dalje puna.
    char mali[21];
    memset(mali, 'x', sizeof(mali));
    PROVERI_JEDNAKO(duzina, Stablo_Prikaz(&s, T0 + 5000, mali, 20));
    PROVERI_JEDNAKO(19, strlen(mali));
    PROVERI(strncmp(ocekivano, mali, 19) == 0);
    PROVERI_JEDNAKO('x', mali[20]);
    PROVERI_JEDNAKO(duzina, Stablo_Prikaz(&s, T0 + 5000, nullptr, 0));
    Stablo_Oslobodi(&s);
}

/// Svih 999 agregatora u jednom lancu: obilazak nije rekurzivan, a prikaz ima 999 redova.
TEST(Stablo_NajdubljeStablo)
{
    Stablo s;
    PROVERI(Stablo_Inicijalizuj(&s));
    for (uint32_t id = Konst::ID_AGREGATORA_MAX; id >= 1; --id) {
        PROVERI(Azuriraj(&s, id, id - 1, T0));
    }
    PROVERI_JEDNAKO(999, Stablo_Broj(&s));

    const size_t duzina = Stablo_Prikaz(&s, T0, nullptr, 0);
    char* tekst = static_cast<char*>(malloc(duzina + 1));
    PROVERI(tekst != nullptr);
    const size_t upisano = Stablo_Prikaz(&s, T0, tekst, duzina + 1);
    uint32_t redova = 0;
    for (const char* z = tekst; *z != '\0'; ++z) {
        redova += *z == '\n' ? 1 : 0;
    }
    free(tekst);
    PROVERI_JEDNAKO(duzina, upisano);
    PROVERI_JEDNAKO(999, redova);
    Stablo_Oslobodi(&s);
}
