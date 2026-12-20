/**
 * @file bajt_bafer.cpp
 * Proširivi bafer bajtova za izlaz veze u T_send (K8). Opis je u bajt_bafer.h.
 */

#include "bajt_bafer.h"

#include <stdlib.h>
#include <string.h>

void BajtBafer_Inicijalizuj(BajtBafer* b)
{
    *b = {};
}

void BajtBafer_Oslobodi(BajtBafer* b)
{
    free(b->podaci);
    BajtBafer_Inicijalizuj(b);
}

bool BajtBafer_Dodaj(BajtBafer* b, const uint8_t* izvor, uint32_t n)
{
    if (n == 0) {
        return true;
    }
    if (n > UINT32_MAX - b->duzina) {
        return false;
    }

    const uint32_t potrebno = b->duzina + n;
    if (potrebno > b->kapacitet) {
        uint32_t novi = b->kapacitet < 64 ? 64 : b->kapacitet;
        while (novi < potrebno) {
            novi = novi > UINT32_MAX / 2 ? UINT32_MAX : novi * 2;
        }

        uint8_t* niz = static_cast<uint8_t*>(malloc(novi));
        if (niz == nullptr) {
            return false;
        }
        if (b->duzina != 0) {
            memcpy(niz, b->podaci + b->pocetak, b->duzina);
        }
        free(b->podaci);
        b->podaci = niz;
        b->kapacitet = novi;
        b->pocetak = 0;
    } else if (potrebno > b->kapacitet - b->pocetak) {
        memmove(b->podaci, b->podaci + b->pocetak, b->duzina);
        b->pocetak = 0;
    }

    memcpy(b->podaci + b->pocetak + b->duzina, izvor, n);
    b->duzina = potrebno;
    return true;
}

const uint8_t* BajtBafer_Podaci(const BajtBafer* b)
{
    return b->duzina == 0 ? nullptr : b->podaci + b->pocetak;
}

uint32_t BajtBafer_Duzina(const BajtBafer* b)
{
    return b->duzina;
}

void BajtBafer_Ukloni(BajtBafer* b, uint32_t n)
{
    if (n >= b->duzina) {
        BajtBafer_Isprazni(b);
    } else {
        b->pocetak += n;
        b->duzina -= n;
    }
}

void BajtBafer_Isprazni(BajtBafer* b)
{
    if (b->kapacitet > BAJT_BAFER_ZADRZI_B) {
        BajtBafer_Oslobodi(b);
    } else {
        b->pocetak = 0;
        b->duzina = 0;
    }
}
