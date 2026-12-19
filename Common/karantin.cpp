#include "platforma.h"

#include "karantin.h"

/// Snaga jedne prekinute veze.
struct ZapisKarantina {
    uint64_t istice_ms;  ///< od tog trenutka iznos sme da se oslobodi
    SnagaW   iznos;
};

/// Zapis koji čuva dati čvor reda.
static const ZapisKarantina* Zapis(ListaCvor* cvor)
{
    return static_cast<const ZapisKarantina*>(Lista_Vrednost(cvor));
}

void Karantin_Inicijalizuj(Karantin* k, uint32_t trajanje_ms)
{
    *k = {};
    Lista_Inicijalizuj(&k->zapisi, sizeof(ZapisKarantina));
    k->trajanje_ms = trajanje_ms;
}

void Karantin_Oslobodi(Karantin* k)
{
    Lista_Oslobodi(&k->zapisi);
    *k = {};
}

void Karantin_Isprazni(Karantin* k)
{
    Lista_Isprazni(&k->zapisi);
    k->ukupno = 0;
}

bool Karantin_Dodaj(Karantin* k, SnagaW iznos, uint64_t sada_ms)
{
    if (iznos == 0) {
        return true;
    }

    const ZapisKarantina zapis = {sada_ms + k->trajanje_ms, iznos};
    if (Lista_DodajNaKraj(&k->zapisi, &zapis) == nullptr) {
        return false;
    }
    k->ukupno += iznos;
    return true;
}

uint64_t Karantin_SkiniIstekle(Karantin* k, uint64_t sada_ms)
{
    uint64_t oslobodjeno = 0;
    ListaCvor* prvi = Lista_Prvi(&k->zapisi);
    while (prvi != nullptr && Zapis(prvi)->istice_ms <= sada_ms) {
        oslobodjeno += Zapis(prvi)->iznos;
        Lista_Ukloni(&k->zapisi, prvi, nullptr);
        prvi = Lista_Prvi(&k->zapisi);
    }
    k->ukupno -= oslobodjeno;
    return oslobodjeno;
}

uint64_t Karantin_Ukupno(const Karantin* k)
{
    return k->ukupno;
}

uint32_t Karantin_Broj(const Karantin* k)
{
    return Lista_Broj(&k->zapisi);
}
