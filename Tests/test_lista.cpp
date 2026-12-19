#include "platforma.h"

#include "lista.h"
#include "test_okvir.h"

/// Primer zahteva koji čeka roditelja, kao u listi čekanja T_obrada.
struct Zahtev {
    uint64_t rok_ms;
    uint32_t klijent;
    uint32_t snaga;
};

static uint32_t Broj(ListaCvor* cvor)
{
    return *static_cast<uint32_t*>(Lista_Vrednost(cvor));
}

/// Pravi listu sa brojevima 0, 1, ..., koliko - 1.
static bool Napravi(Lista* l, uint32_t koliko)
{
    bool uspeh = Lista_Inicijalizuj(l, sizeof(uint32_t));
    for (uint32_t i = 0; i < koliko; ++i) {
        uspeh = Lista_DodajNaKraj(l, &i) != nullptr && uspeh;
    }
    return uspeh;
}

/// Proverava redosled i veze u oba smera, krajeve liste i broj elemenata.
static bool Sadrzi(const Lista* l, const uint32_t* ocekivano, uint32_t n)
{
    if (Lista_Broj(l) != n) {
        return false;
    }
    ListaCvor* prethodni = nullptr;
    ListaCvor* cvor = Lista_Prvi(l);
    for (uint32_t i = 0; i < n; ++i) {
        if (cvor == nullptr || Broj(cvor) != ocekivano[i] || Lista_Prethodni(cvor) != prethodni) {
            return false;
        }
        prethodni = cvor;
        cvor = Lista_Sledeci(cvor);
    }
    return cvor == nullptr && Lista_Poslednji(l) == prethodni;
}

/// Nova lista je prazna, a dvostruko oslobađanje ostavlja sva polja na nuli.
TEST(Lista_InicijalizacijaIOslobadjanje)
{
    Lista l;
    PROVERI(Lista_Inicijalizuj(&l, sizeof(uint32_t)));
    PROVERI(Sadrzi(&l, nullptr, 0));
    const uint32_t v = 1;
    PROVERI(Lista_DodajNaKraj(&l, &v) != nullptr);

    Lista_Oslobodi(&l);
    Lista_Oslobodi(&l);
    PROVERI(Sadrzi(&l, nullptr, 0));
    PROVERI_JEDNAKO(0, l.velicina_vrednosti);
}

/// Bez ispravne inicijalizacije dodavanje ne uspeva, a ostale operacije su bezbedne.
TEST(Lista_NeinicijalizovanaLista)
{
    Lista l;
    PROVERI(!Lista_Inicijalizuj(&l, 0));
    const uint32_t v = 1;
    PROVERI(Lista_DodajNaKraj(&l, &v) == nullptr);
    Lista_Isprazni(&l);
    PROVERI(Sadrzi(&l, nullptr, 0));
    Lista_Oslobodi(&l);
}

/// Dodavanje bez vrednosti se odbija, a postojeći elementi ostaju.
TEST(Lista_DodavanjeBezVrednosti)
{
    Lista l;
    PROVERI(Lista_Inicijalizuj(&l, sizeof(uint32_t)));
    PROVERI(Lista_DodajNaKraj(&l, nullptr) == nullptr);
    PROVERI_JEDNAKO(0, Lista_Broj(&l));
    PROVERI(Lista_Prvi(&l) == nullptr);

    const uint32_t v = 7;
    ListaCvor* cvor = Lista_DodajNaKraj(&l, &v);
    PROVERI(cvor != nullptr);
    PROVERI(Lista_DodajNaKraj(&l, nullptr) == nullptr);
    PROVERI_JEDNAKO(1, Lista_Broj(&l));
    PROVERI(Lista_Poslednji(&l) == cvor);
    Lista_Oslobodi(&l);
}

/// Elementi se uzimaju sa početka redom kojim su dodati.
TEST(Lista_Fifo)
{
    Lista l;
    PROVERI(Napravi(&l, 5));
    const uint32_t svi[] = {0, 1, 2, 3, 4};
    PROVERI(Sadrzi(&l, svi, 5));
    for (uint32_t i = 0; i < 5; ++i) {
        uint32_t uklonjena = 99;
        Lista_Ukloni(&l, Lista_Prvi(&l), &uklonjena);
        PROVERI_JEDNAKO(i, uklonjena);
        PROVERI(Sadrzi(&l, svi + i + 1, 4 - i));
    }
    Lista_Oslobodi(&l);
}

/// Uklanjanje preko poznatog čvora: sredina, početak, kraj i jedini preostali element.
TEST(Lista_UklanjanjeSvihPolozaja)
{
    Lista l;
    PROVERI(Lista_Inicijalizuj(&l, sizeof(uint32_t)));
    ListaCvor* c[4] = {};
    for (uint32_t i = 0; i < 4; ++i) {
        c[i] = Lista_DodajNaKraj(&l, &i);
        PROVERI(c[i] != nullptr);
    }

    uint32_t uklonjena = 99;
    Lista_Ukloni(&l, c[1], &uklonjena);
    PROVERI_JEDNAKO(1, uklonjena);
    const uint32_t bez_sredine[] = {0, 2, 3};
    PROVERI(Sadrzi(&l, bez_sredine, 3));

    Lista_Ukloni(&l, c[0], nullptr);
    const uint32_t bez_pocetka[] = {2, 3};
    PROVERI(Sadrzi(&l, bez_pocetka, 2));

    Lista_Ukloni(&l, c[3], nullptr);
    const uint32_t bez_kraja[] = {2};
    PROVERI(Sadrzi(&l, bez_kraja, 1));

    Lista_Ukloni(&l, c[2], nullptr);
    PROVERI(Sadrzi(&l, nullptr, 0));

    // Ispražnjena lista ponovo prima elemente.
    const uint32_t nova = 7;
    PROVERI(Lista_DodajNaKraj(&l, &nova) != nullptr);
    PROVERI(Sadrzi(&l, &nova, 1));
    Lista_Oslobodi(&l);
}

/// Lista čuva kopiju: izmena originala je ne menja, a izmena preko čvora ostaje upisana.
TEST(Lista_VrednostSeKopira)
{
    Lista l;
    PROVERI(Lista_Inicijalizuj(&l, sizeof(Zahtev)));
    Zahtev z = {UINT64_MAX, 7, 1500};
    ListaCvor* cvor = Lista_DodajNaKraj(&l, &z);
    PROVERI(cvor != nullptr);
    z = {};

    Zahtev* u_listi = static_cast<Zahtev*>(Lista_Vrednost(cvor));
    PROVERI(u_listi->rok_ms == UINT64_MAX);
    PROVERI_JEDNAKO(7, u_listi->klijent);
    PROVERI_JEDNAKO(1500, u_listi->snaga);
    u_listi->snaga = 900;
    Lista_Ukloni(&l, cvor, &z);
    PROVERI_JEDNAKO(900, z.snaga);
    Lista_Oslobodi(&l);
}

/// Lista čekanja: istekli zahtevi se vade iz sredine jednim obilaskom, uz tačan zbir W.
TEST(Lista_ObilazakSaUklanjanjem)
{
    Lista l;
    PROVERI(Lista_Inicijalizuj(&l, sizeof(Zahtev)));
    uint64_t W = 0;
    for (uint32_t i = 0; i < 10; ++i) {
        const Zahtev z = {i % 3 == 0 ? 100ULL : 900ULL, i, 10 + i};
        PROVERI(Lista_DodajNaKraj(&l, &z) != nullptr);
        W += z.snaga;
    }

    ListaCvor* cvor = Lista_Prvi(&l);
    while (cvor != nullptr) {
        ListaCvor* sledeci = Lista_Sledeci(cvor);
        const Zahtev* z = static_cast<const Zahtev*>(Lista_Vrednost(cvor));
        if (z->rok_ms <= 500) {
            W -= z->snaga;
            Lista_Ukloni(&l, cvor, nullptr);
        }
        cvor = sledeci;
    }

    const uint32_t ostali[] = {1, 2, 4, 5, 7, 8};
    PROVERI_JEDNAKO(6, Lista_Broj(&l));
    uint64_t zbir = 0;
    uint32_t i = 0;
    for (cvor = Lista_Prvi(&l); cvor != nullptr; cvor = Lista_Sledeci(cvor)) {
        const Zahtev* z = static_cast<const Zahtev*>(Lista_Vrednost(cvor));
        PROVERI_JEDNAKO(ostali[i], z->klijent);
        zbir += z->snaga;
        ++i;
    }
    PROVERI_JEDNAKO(zbir, W);
    Lista_Oslobodi(&l);
}

/// Odbijanje sa kraja liste kada roditelj ne odobri sve: ostaju najstariji zahtevi.
TEST(Lista_UklanjanjeSaKraja)
{
    Lista l;
    PROVERI(Napravi(&l, 6));
    while (Lista_Broj(&l) > 2) {
        Lista_Ukloni(&l, Lista_Poslednji(&l), nullptr);
    }
    const uint32_t najstariji[] = {0, 1};
    PROVERI(Sadrzi(&l, najstariji, 2));
    Lista_Oslobodi(&l);
}

/// Ispražnjena lista zadržava veličinu vrednosti i može ponovo da se koristi.
TEST(Lista_Praznjenje)
{
    Lista l;
    PROVERI(Napravi(&l, 100));
    Lista_Isprazni(&l);
    PROVERI(Sadrzi(&l, nullptr, 0));
    const uint32_t nova = 5;
    PROVERI(Lista_DodajNaKraj(&l, &nova) != nullptr);
    PROVERI(Sadrzi(&l, &nova, 1));
    Lista_Oslobodi(&l);
}

/// 10.000 pseudoslučajnih dodavanja i uklanjanja daje isti redosled kao običan niz.
TEST(Lista_PoredjenjeSaNizom)
{
    const uint32_t NAJVISE = 64;
    uint32_t   vrednosti[NAJVISE] = {};
    ListaCvor* cvorovi[NAJVISE] = {};
    uint32_t   n = 0;

    Lista l;
    PROVERI(Lista_Inicijalizuj(&l, sizeof(uint32_t)));
    uint32_t x = 2463534242U;  // xorshift32 sa stalnim početkom: test je ponovljiv
    for (uint32_t korak = 0; korak < 10000; ++korak) {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        const bool dodaj = n == 0 || (n < NAJVISE && (x & 1) != 0);
        if (dodaj) {
            vrednosti[n] = korak;
            cvorovi[n] = Lista_DodajNaKraj(&l, &korak);
            PROVERI(cvorovi[n] != nullptr);
            ++n;
        } else {
            const uint32_t i = (x >> 8) % n;
            uint32_t uklonjena = 0;
            Lista_Ukloni(&l, cvorovi[i], &uklonjena);
            PROVERI_JEDNAKO(vrednosti[i], uklonjena);
            --n;
            for (uint32_t j = i; j < n; ++j) {
                vrednosti[j] = vrednosti[j + 1];
                cvorovi[j] = cvorovi[j + 1];
            }
        }
        PROVERI(Sadrzi(&l, vrednosti, n));
    }
    Lista_Oslobodi(&l);
}
