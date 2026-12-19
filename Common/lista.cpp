#include "platforma.h"

#include "lista.h"

#include <stdlib.h>
#include <string.h>

// Vrednost počinje odmah iza čvora, pa veličina čvora mora da očuva poravnanje polja od 8 bajtova.
static_assert(sizeof(ListaCvor) % 8 == 0, "vrednost iza cvora ne bi bila poravnata");

bool Lista_Inicijalizuj(Lista* l, uint32_t velicina_vrednosti)
{
    *l = {};
    l->velicina_vrednosti = velicina_vrednosti;
    return velicina_vrednosti != 0;
}

void Lista_Oslobodi(Lista* l)
{
    Lista_Isprazni(l);
    *l = {};
}

void Lista_Isprazni(Lista* l)
{
    ListaCvor* cvor = l->prvi;
    while (cvor != nullptr) {
        ListaCvor* sledeci = cvor->sledeci;
        free(cvor);
        cvor = sledeci;
    }
    l->prvi = nullptr;
    l->poslednji = nullptr;
    l->broj = 0;
}

uint32_t Lista_Broj(const Lista* l)
{
    return l->broj;
}

ListaCvor* Lista_DodajNaKraj(Lista* l, const void* vrednost)
{
    if (vrednost == nullptr || l->velicina_vrednosti == 0 || l->broj == UINT32_MAX) {
        return nullptr;
    }

    const size_t velicina = sizeof(ListaCvor) + l->velicina_vrednosti;
    ListaCvor* cvor = static_cast<ListaCvor*>(malloc(velicina));
    if (cvor == nullptr) {
        return nullptr;
    }
    memcpy(Lista_Vrednost(cvor), vrednost, l->velicina_vrednosti);

    cvor->prethodni = l->poslednji;
    cvor->sledeci = nullptr;
    if (l->poslednji != nullptr) {
        l->poslednji->sledeci = cvor;
    } else {
        l->prvi = cvor;
    }
    l->poslednji = cvor;
    ++l->broj;
    return cvor;
}

ListaCvor* Lista_Prvi(const Lista* l)
{
    return l->prvi;
}

ListaCvor* Lista_Poslednji(const Lista* l)
{
    return l->poslednji;
}

ListaCvor* Lista_Sledeci(const ListaCvor* cvor)
{
    return cvor->sledeci;
}

ListaCvor* Lista_Prethodni(const ListaCvor* cvor)
{
    return cvor->prethodni;
}

void* Lista_Vrednost(ListaCvor* cvor)
{
    return cvor + 1;
}

void Lista_Ukloni(Lista* l, ListaCvor* cvor, void* uklonjena)
{
    if (uklonjena != nullptr) {
        memcpy(uklonjena, Lista_Vrednost(cvor), l->velicina_vrednosti);
    }

    // Susedi se povezuju međusobno. Ako suseda nema, pomera se početak ili kraj liste.
    if (cvor->prethodni != nullptr) {
        cvor->prethodni->sledeci = cvor->sledeci;
    } else {
        l->prvi = cvor->sledeci;
    }
    if (cvor->sledeci != nullptr) {
        cvor->sledeci->prethodni = cvor->prethodni;
    } else {
        l->poslednji = cvor->prethodni;
    }
    free(cvor);
    --l->broj;
}
