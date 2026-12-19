#include "platforma.h"

#include "stablo.h"

#include "konstante.h"

#include <stdarg.h>
#include <stdio.h>

static StabloCvor* NadjiCvor(const Stablo* s, uint32_t id)
{
    return static_cast<StabloCvor*>(HashMap_Nadji(&s->cvorovi, id));
}

/// Povezuje čvor ispod roditelja, na mesto po rastućem id-ju. Čvor ne sme već biti povezan.
static void Povezi(StabloCvor* roditelj, StabloCvor* cvor)
{
    StabloCvor** veza = &roditelj->prvo_dete;
    while (*veza != nullptr && (*veza)->id < cvor->id) {
        veza = &(*veza)->sledeci_brat;
    }
    cvor->roditelj = roditelj;
    cvor->sledeci_brat = *veza;
    *veza = cvor;
}

/// Izdvaja čvor iz liste dece njegovog roditelja. Podstablo čvora ostaje uz njega.
static void Odvezi(StabloCvor* cvor)
{
    StabloCvor** veza = &cvor->roditelj->prvo_dete;
    while (*veza != cvor) {
        veza = &(*veza)->sledeci_brat;
    }
    *veza = cvor->sledeci_brat;
    cvor->roditelj = nullptr;
    cvor->sledeci_brat = nullptr;
}

/// Vraća čvor sa datim id-jem. Ako ga nema, pravi ga bez podataka, ispod Izvora.
static StabloCvor* NadjiIliNapravi(Stablo* s, uint32_t id)
{
    StabloCvor* cvor = NadjiCvor(s, id);
    if (cvor == nullptr) {
        cvor = static_cast<StabloCvor*>(HashMap_Dodaj(&s->cvorovi, id, nullptr));
        if (cvor != nullptr) {
            cvor->id = id;
            Povezi(s->izvor, cvor);
        }
    }
    return cvor;
}

/// Da li je `predak` isti čvor kao `cvor` ili neki čvor iznad njega.
static bool JePredak(const StabloCvor* predak, const StabloCvor* cvor)
{
    while (cvor != nullptr && cvor != predak) {
        cvor = cvor->roditelj;
    }
    return cvor != nullptr;
}

/// Vraća čvorove koji su zbog kruga privremeno ispod Izvora na mesto iz njihovog poslednjeg
/// STATUS-a, čim to više ne pravi krug. Vreme STATUS-a se ne menja.
static void VratiOdvojene(Stablo* s)
{
    StabloCvor* c = s->izvor->prvo_dete;
    while (c != nullptr) {
        StabloCvor* sledeci = c->sledeci_brat;
        StabloCvor* roditelj = c->ima_status ? NadjiCvor(s, c->status.parent_id) : nullptr;
        if (roditelj != nullptr && roditelj != s->izvor && !JePredak(c, roditelj)) {
            Odvezi(c);
            Povezi(roditelj, c);
        }
        c = sledeci;
    }
}

/// Sledeći čvor pri obilasku u kome roditelj ide pre dece. Menja dubinu. nullptr na kraju.
static const StabloCvor* Sledeci(const StabloCvor* cvor, uint32_t* dubina)
{
    if (cvor->prvo_dete != nullptr) {
        ++*dubina;
        return cvor->prvo_dete;
    }
    while (cvor != nullptr && cvor->sledeci_brat == nullptr) {
        cvor = cvor->roditelj;
        --*dubina;
    }
    return cvor != nullptr ? cvor->sledeci_brat : nullptr;
}

/// Tekst koji se dopisuje u bafer ograničene dužine.
struct Pisac {
    char*  tekst;
    size_t kapacitet;
    size_t duzina;  ///< dužina celog teksta, i kada ne staje u bafer
};

/// Dopisuje formatiran tekst. Ono što ne staje se odseca, ali se računa u dužinu.
static void Dopisi(Pisac* p, const char* format, ...)
{
    char* odrediste = nullptr;
    size_t slobodno = 0;
    if (p->duzina < p->kapacitet) {
        odrediste = p->tekst + p->duzina;
        slobodno = p->kapacitet - p->duzina;
    }
    va_list argumenti;
    va_start(argumenti, format);
    const int n = vsnprintf(odrediste, slobodno, format, argumenti);
    va_end(argumenti);
    if (n > 0) {
        p->duzina += static_cast<size_t>(n);
    }
}

/// Dopisuje npr. "H=1.500": vrednost u W prikazanu u kW, bez zaokruživanja.
static void DopisiKw(Pisac* p, const char* oznaka, SnagaW vrednost)
{
    Dopisi(p, "%s=%u.%03u ", oznaka, vrednost / 1000, vrednost % 1000);
}

bool Stablo_Inicijalizuj(Stablo* s)
{
    *s = {};
    if (!HashMap_Inicijalizuj(&s->cvorovi, sizeof(StabloCvor), 16)) {
        return false;
    }
    s->izvor = static_cast<StabloCvor*>(
        HashMap_Dodaj(&s->cvorovi, Konst::ID_IZVORA, nullptr));
    if (s->izvor == nullptr) {
        Stablo_Oslobodi(s);
        return false;
    }
    s->izvor->id = Konst::ID_IZVORA;
    return true;
}

void Stablo_Oslobodi(Stablo* s)
{
    HashMap_Oslobodi(&s->cvorovi);
    s->izvor = nullptr;
}

bool Stablo_Azuriraj(Stablo* s, const TeloStatus* status, uint64_t sada_ms)
{
    if (s->izvor == nullptr || status->id == Konst::ID_IZVORA || status->id == status->parent_id) {
        return false;
    }
    StabloCvor* roditelj = NadjiIliNapravi(s, status->parent_id);
    StabloCvor* cvor = roditelj != nullptr ? NadjiIliNapravi(s, status->id) : nullptr;
    if (cvor == nullptr) {
        return false;
    }

    if (cvor->roditelj != roditelj) {
        // Čvorovi su zamenili mesta, a nisu još svi javili novi položaj. Novi roditelj do tada ide
        // ispod Izvora, da u stablu ne bi nastao krug, a na mesto ga vraća VratiOdvojene.
        if (JePredak(cvor, roditelj)) {
            Odvezi(roditelj);
            Povezi(s->izvor, roditelj);
        }
        Odvezi(cvor);
        Povezi(roditelj, cvor);
    }
    cvor->status = *status;
    cvor->vreme_statusa_ms = sada_ms;
    cvor->ima_status = true;
    VratiOdvojene(s);
    return true;
}

const StabloCvor* Stablo_Nadji(const Stablo* s, uint32_t id)
{
    return NadjiCvor(s, id);
}

uint32_t Stablo_Broj(const Stablo* s)
{
    return s->izvor != nullptr ? HashMap_Broj(&s->cvorovi) - 1 : 0;
}

bool StabloCvor_Dostupan(const StabloCvor* cvor, uint64_t sada_ms)
{
    // T_ispis može da uzme vreme malo pre nego što T_prijem upiše noviji STATUS.
    return cvor->ima_status &&
           (sada_ms <= cvor->vreme_statusa_ms ||
            sada_ms - cvor->vreme_statusa_ms <= Konst::STATUS_ZASTAREO_MS);
}

size_t Stablo_Prikaz(const Stablo* s, uint64_t sada_ms, char* tekst, size_t kapacitet)
{
    Pisac p = {tekst, kapacitet, 0};
    if (kapacitet > 0) {
        tekst[0] = '\0';
    }

    uint32_t dubina = 0;
    const StabloCvor* c = s->izvor != nullptr ? Sledeci(s->izvor, &dubina) : nullptr;
    while (c != nullptr) {
        for (uint32_t i = 0; i < dubina; ++i) {
            Dopisi(&p, "  ");
        }
        Dopisi(&p, "Agregator %u: ", c->id);
        if (!c->ima_status) {
            Dopisi(&p, "[CEKA PRVI STATUS]\n");
        } else {
            DopisiKw(&p, "B", c->status.B);
            DopisiKw(&p, "H", c->status.H);
            DopisiKw(&p, "U", c->status.U);
            DopisiKw(&p, "R", c->status.R);
            DopisiKw(&p, "W", c->status.W);
            Dopisi(&p, "kW, uredjaja %u, dece %u", static_cast<unsigned>(c->status.br_uredjaja),
                   static_cast<unsigned>(c->status.br_dece));
            if (!StabloCvor_Dostupan(c, sada_ms)) {
                Dopisi(&p, " [NEDOSTUPAN, STATUS pre %llu s]",
                       static_cast<unsigned long long>((sada_ms - c->vreme_statusa_ms) / 1000));
            }
            Dopisi(&p, "\n");
        }
        c = Sledeci(c, &dubina);
    }
    return p.duzina;
}
