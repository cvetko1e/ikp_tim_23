#include "platforma.h"

#include "kruzni_bafer.h"

#include <stdlib.h>
#include <string.h>

/// Vraća manju od dve dužine u bajtovima.
static uint32_t Manji(uint32_t a, uint32_t b)
{
    return a < b ? a : b;
}

/// Za pomeraj do kapaciteta računa indeks bez prekoračenja pri sabiranju.
static uint32_t Indeks(const KruzniBafer* kb, uint32_t pomeraj)
{
    const uint32_t do_kraja = kb->kapacitet - kb->pocetak;
    return pomeraj < do_kraja ? kb->pocetak + pomeraj : pomeraj - do_kraja;
}

bool KruzniBafer_Inicijalizuj(KruzniBafer* kb, uint32_t kapacitet)
{
    *kb = {};
    if (kapacitet == 0) {
        return false;
    }

    kb->podaci = static_cast<uint8_t*>(malloc(kapacitet));
    if (kb->podaci == nullptr) {
        return false;
    }
    kb->kapacitet = kapacitet;
    return true;
}

void KruzniBafer_Oslobodi(KruzniBafer* kb)
{
    free(kb->podaci);
    *kb = {};
}

void KruzniBafer_Isprazni(KruzniBafer* kb)
{
    kb->pocetak = 0;
    kb->popunjeno = 0;
}

uint32_t KruzniBafer_Popunjeno(const KruzniBafer* kb)
{
    return kb->popunjeno;
}

uint32_t KruzniBafer_Slobodno(const KruzniBafer* kb)
{
    return kb->kapacitet - kb->popunjeno;
}

uint32_t KruzniBafer_Upisi(KruzniBafer* kb, const uint8_t* izvor, uint32_t n)
{
    n = Manji(n, KruzniBafer_Slobodno(kb));
    if (n == 0) {
        return 0;
    }

    const uint32_t kraj = Indeks(kb, kb->popunjeno);
    const uint32_t prvi = Manji(n, kb->kapacitet - kraj);
    memcpy(kb->podaci + kraj, izvor, prvi);
    if (prvi < n) {
        memcpy(kb->podaci, izvor + prvi, n - prvi);
    }
    kb->popunjeno += n;
    return n;
}

uint32_t KruzniBafer_Zaviri(const KruzniBafer* kb, uint32_t pomeraj, uint8_t* odrediste, uint32_t n)
{
    if (pomeraj >= kb->popunjeno || n == 0) {
        return 0;
    }

    n = Manji(n, kb->popunjeno - pomeraj);
    const uint32_t od = Indeks(kb, pomeraj);
    const uint32_t prvi = Manji(n, kb->kapacitet - od);
    memcpy(odrediste, kb->podaci + od, prvi);
    if (prvi < n) {
        memcpy(odrediste + prvi, kb->podaci, n - prvi);
    }
    return n;
}

uint32_t KruzniBafer_Procitaj(KruzniBafer* kb, uint8_t* odrediste, uint32_t n)
{
    const uint32_t procitano = KruzniBafer_Zaviri(kb, 0, odrediste, n);
    return KruzniBafer_Preskoci(kb, procitano);
}

uint32_t KruzniBafer_Preskoci(KruzniBafer* kb, uint32_t n)
{
    n = Manji(n, kb->popunjeno);
    kb->pocetak = Indeks(kb, n);
    kb->popunjeno -= n;
    return n;
}

uint8_t* KruzniBafer_SlobodanDeo(KruzniBafer* kb, uint32_t* duzina)
{
    const uint32_t slobodno = KruzniBafer_Slobodno(kb);
    if (slobodno == 0) {
        *duzina = 0;
        return nullptr;
    }

    const uint32_t kraj = Indeks(kb, kb->popunjeno);
    *duzina = Manji(slobodno, kb->kapacitet - kraj);
    return kb->podaci + kraj;
}

void KruzniBafer_PotvrdiUpis(KruzniBafer* kb, uint32_t n)
{
    kb->popunjeno += Manji(n, KruzniBafer_Slobodno(kb));
}
