#include "platforma.h"

#include "trag.h"

#include <stdio.h>
#include <stdlib.h>

bool Trag_Inicijalizuj(Trag* t, uint32_t najvise)
{
    *t = {};
    if (najvise == 0) {
        return true;
    }
    t->zapisi = static_cast<ZapisTraga*>(calloc(najvise, sizeof(ZapisTraga)));
    if (t->zapisi == nullptr) {
        return false;
    }
    t->najvise = najvise;
    return true;
}

void Trag_Oslobodi(Trag* t)
{
    free(t->zapisi);
    *t = {};
}

void Trag_Dodaj(Trag* t, const ZapisTraga* zapis)
{
    if (t->broj < t->najvise) {
        t->zapisi[t->broj++] = *zapis;
    } else if (t->najvise > 0) {
        ++t->odbaceno;
    }
}

bool Trag_Sacuvaj(const Trag* t, uint32_t id_cvora, const char* putanja)
{
    FILE* f = nullptr;
    if (fopen_s(&f, putanja, "w") != 0) {
        return false;
    }
    fprintf(f, "vreme_ms,cvor,posiljalac,req_id,snaga_w,odluka,razlog,up_req_id,cekao,"
               "odgovor_req_id\n");
    for (uint32_t i = 0; i < t->broj; ++i) {
        const ZapisTraga* z = &t->zapisi[i];
        fprintf(f, "%llu,%u,%u,%u,%u,%s,%s,%u,%d,%u\n",
                static_cast<unsigned long long>(z->vreme_ms), id_cvora, z->id_posiljaoca,
                z->req_id, z->snaga,
                z->razlog == Razlog::OK ? "odobreno" : "odbijeno", Razlog_Ime(z->razlog),
                z->up_req_id, z->cekao ? 1 : 0, z->odgovor_req_id);
    }
    const bool upisano = ferror(f) == 0;
    return fclose(f) == 0 && upisano;
}
