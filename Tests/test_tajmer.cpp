/**
 * @file test_tajmer.cpp
 * Testovi rasporeda TICK poruka, čekanja na pun red i gašenja T_tajmer (K9).
 */

#include "tajmer.h"
#include "test_okvir.h"

namespace {

struct Okruzenje {
    Red    ulaz = {};
    Tajmer tajmer = {};
    bool   ok;

    /// Priprema red stalnog kapaciteta za jedan test.
    explicit Okruzenje(uint32_t mesta = 64) : ok(Red_Inicijalizuj(&ulaz, mesta, mesta)) {}

    /// Zatvaranje reda oslobađa i nit zaglavljenu na upisu ako PROVERI prekine test.
    ~Okruzenje()
    {
        if (ok) {
            Red_Zatvori(&ulaz);
            Tajmer_Zaustavi(&tajmer);
            Red_Oslobodi(&ulaz);
        }
    }

    Okruzenje(const Okruzenje&) = delete;
    Okruzenje& operator=(const Okruzenje&) = delete;
};

}  // namespace

/// Neuspelo pokretanje ostavlja tajmer spreman za ponovljeno gašenje.
TEST(Tajmer_NeispravniArgumenti)
{
    Okruzenje o;
    PROVERI(o.ok);
    PROVERI(!Tajmer_Pokreni(&o.tajmer, nullptr, 20));
    Tajmer_Zaustavi(&o.tajmer);
    Tajmer_Zaustavi(&o.tajmer);
    PROVERI(!Tajmer_Pokreni(&o.tajmer, &o.ulaz, 0));
    Tajmer_Zaustavi(&o.tajmer);
    Tajmer_Zaustavi(&o.tajmer);
}

/// Proverava učestalost, sadržaj i vreme TICK poruka i prestanak upisa posle gašenja.
TEST(Tajmer_PeriodicniTick)
{
    Okruzenje o(4096);  // ni duže zastajanje testne niti ne puni red, pa Zaustavi ne može da zapne
    PROVERI(o.ok);
    const uint64_t pocetak = GetTickCount64();
    PROVERI(Tajmer_Pokreni(&o.tajmer, &o.ulaz, 20));
    Sleep(200);
    const uint64_t kraj = GetTickCount64();
    Tajmer_Zaustavi(&o.tajmer);
    // Ovde se proverava samo da gašenje ne zapne; brz prekid čekanja proverava
    // Tajmer_PrekidaDuguPeriodu. Kad su sva jezgra zauzeta, nit tajmera može da čeka na
    // procesor duže od 100 ms, pa je granica šira.
    PROVERI(GetTickCount64() - kraj < 500);
    const uint64_t broj = Tajmer_Poslato(&o.tajmer);
    PROVERI(broj >= 5 && broj <= 15);
    PROVERI_JEDNAKO(broj, Red_Broj(&o.ulaz));

    Poruka p;
    uint64_t prethodno = pocetak + 20;
    for (uint64_t i = 0; i < broj; ++i) {
        PROVERI(Red_Uzmi(&o.ulaz, &p, 0) == IshodReda::Preuzeto);
        PROVERI(p.tip == TipPoruke::TICK);
        PROVERI_JEDNAKO(0, p.veza.broj);
        PROVERI(p.vreme_prijema_ms >= prethodno && p.vreme_prijema_ms <= GetTickCount64());
        prethodno = p.vreme_prijema_ms;
    }
    PROVERI(Red_Uzmi(&o.ulaz, &p, 80) == IshodReda::Isteklo);
    Tajmer_Zaustavi(&o.tajmer);
}

/// Stop prekida čekanje i kada je do sledeće poruke ostalo mnogo vremena.
TEST(Tajmer_PrekidaDuguPeriodu)
{
    Okruzenje o;
    PROVERI(o.ok);
    // Perioda je deset puta duža od granice ispod, pa i na potpuno zauzetom procesoru
    // test razlikuje prekinuto čekanje od čekanja cele periode.
    PROVERI(Tajmer_Pokreni(&o.tajmer, &o.ulaz, 10000));
    Sleep(20);
    const uint64_t pocetak = GetTickCount64();
    Tajmer_Zaustavi(&o.tajmer);
    PROVERI(GetTickCount64() - pocetak < 1000);
    PROVERI_JEDNAKO(0, Tajmer_Poslato(&o.tajmer));
}

/// Nit izlazi na zatvorenom redu bez signala stop.
TEST(Tajmer_ZatvorenUlaz)
{
    Okruzenje o;
    PROVERI(o.ok);
    // Perioda je daleko iznad koraka GetTickCount64 (oko 16 ms). Sa 20 ms tajmer je
    // povremeno brojao propušten termin i bez stvarnog kašnjenja, pa je provera na kraju padala.
    PROVERI(Tajmer_Pokreni(&o.tajmer, &o.ulaz, 100));
    Poruka p;
    PROVERI(Red_Uzmi(&o.ulaz, &p, 1000) == IshodReda::Preuzeto);
    Red_Zatvori(&o.ulaz);
    PROVERI(WaitForSingleObject(o.tajmer.nit, 1000) == WAIT_OBJECT_0);
    const uint64_t pocetak = GetTickCount64();
    Tajmer_Zaustavi(&o.tajmer);
    PROVERI(GetTickCount64() - pocetak < 100);
    PROVERI_JEDNAKO(0, o.tajmer.propusteno);
}

/// Posle blokiranog upisa smeju odmah da stignu taj TICK i najviše još jedan.
TEST(Tajmer_PunRedPreskaceBezNaleta)
{
    Okruzenje o(1);
    PROVERI(o.ok);
    const Poruka prepreka = Poruka_Napravi(TipPoruke::STATUS);
    PROVERI(Red_Stavi(&o.ulaz, &prepreka));
    PROVERI(Tajmer_Pokreni(&o.tajmer, &o.ulaz, 40));
    Sleep(400);  // dovoljno da nit i na opterećenoj mašini zapne na punom redu i propusti termine
    PROVERI_JEDNAKO(0, Tajmer_Poslato(&o.tajmer));

    Poruka p;
    const uint64_t nastavak = GetTickCount64();
    PROVERI(Red_Uzmi(&o.ulaz, &p, 0) == IshodReda::Preuzeto);
    PROVERI(p.tip == TipPoruke::STATUS);
    for (int i = 0; i < 3; ++i) {
        PROVERI(Red_Uzmi(&o.ulaz, &p, 1000) == IshodReda::Preuzeto);
        PROVERI(p.tip == TipPoruke::TICK);
    }
    PROVERI(GetTickCount64() - nastavak >= 30);
    PROVERI(InterlockedCompareExchange64(&o.tajmer.propusteno, 0, 0) > 0);
}
