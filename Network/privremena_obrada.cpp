/**
 * @file privremena_obrada.cpp
 * Privremena T_obrada (K9) bez budžeta. Opis je u privremena_obrada.h.
 */

#include "privremena_obrada.h"

#include <stdio.h>
#include <string.h>

namespace {

/// Da li su dva identiteta ista veza.
bool IstaVeza(const IdVeze& a, const IdVeze& b)
{
    return a.soket == b.soket && a.broj == b.broj;
}

/// Stavlja poruku za vezu u izlazni red. Kada nema memorije za proširenje reda, ponavlja upis:
/// izgubljen ZATVORI bi ostavio soket otvoren, a izgubljen ACK dete bez odgovora. Neuspeh
/// ostaje samo za zatvoren red (gašenje).
void Posalji(ObradaOkruzenje* okr, Poruka* p, const IdVeze& veza)
{
    p->veza = veza;
    while (!Red_Stavi(okr->izlaz, p) && !Red_JeZatvoren(okr->izlaz)) {
        Sleep(10);
    }
}

/// ZATVORI za vezu koju je T_io izbacila (tačno jednom po DISCONNECT ili PARENT_DOWN).
void Zatvori(ObradaOkruzenje* okr, const IdVeze& veza)
{
    Poruka z = Poruka_Napravi(TipPoruke::ZATVORI);
    Posalji(okr, &z, veza);
}

/// Obrađuje jedan događaj. Vraća false posle SHUTDOWN-a.
bool Obradi(ObradaOkruzenje* okr, PrivremenaObrada* o, const Poruka& p)
{
    switch (p.tip) {
    case TipPoruke::PARENT_UP:
        o->roditelj = p.veza;
        InterlockedExchange(&o->stanje_roditelja, static_cast<LONG>(StanjeRegistracije::CEKA_ACK));
        break;

    case TipPoruke::REGISTER_ACK:
        if (!IstaVeza(p.veza, o->roditelj)) {
            InterlockedIncrement64(&o->ostalih);  // zakasneli ACK stare veze (PODELA 5.1, tačka 4)
        } else if (p.telo.ack.status == StatusRegistracije::PRIHVACEN) {
            // Brojač pre stanja: ko vidi novo stanje, vidi i brojač.
            InterlockedIncrement64(&o->roditelj_ack);
            InterlockedExchange(&o->stanje_roditelja, static_cast<LONG>(StanjeRegistracije::AKTIVNA));
            if (o->ispis) {
                printf("[obrada] registrovan kod roditelja %u\n",
                       static_cast<unsigned>(p.telo.ack.parent_id));
            }
        } else if (o->ispis) {
            printf("[obrada] roditelj je odbio registraciju: ID %u je vec zauzet\n",
                   static_cast<unsigned>(okr->id));
        }
        break;

    case TipPoruke::PARENT_DOWN:
        Zatvori(okr, p.veza);
        if (IstaVeza(p.veza, o->roditelj)) {
            o->roditelj = {INVALID_SOCKET, 0};
            InterlockedIncrement64(&o->roditelj_prekida);
            InterlockedExchange(&o->stanje_roditelja, static_cast<LONG>(StanjeRegistracije::NEPOVEZAN));
            if (o->ispis) {
                printf("[obrada] veza ka roditelju je prekinuta; ponovno povezivanje\n");
            }
            Roditelj_PonovoPovezi(okr->roditelj, &p.veza);
        }
        break;

    case TipPoruke::REGISTER: {
        Poruka ack = Poruka_Napravi(TipPoruke::REGISTER_ACK);
        ack.telo.ack.status = StatusRegistracije::PRIHVACEN;
        ack.telo.ack.parent_id = okr->id;
        InterlockedIncrement64(&o->dece_registrovano);  // pre slanja: dete ne vidi ACK pre brojača
        Posalji(okr, &ack, p.veza);
        if (o->ispis) {
            printf("[obrada] registrovan %s %u\n",
                   p.telo.reg.tip_klijenta == Uloga::AGREGATOR ? "agregator" : "uredjaj",
                   static_cast<unsigned>(p.telo.reg.id));
        }
        break;
    }

    case TipPoruke::DISCONNECT:
        Zatvori(okr, p.veza);
        InterlockedIncrement64(&o->dece_prekida);
        break;

    case TipPoruke::TICK:
        InterlockedIncrement64(&o->tickova);
        break;

    case TipPoruke::SHUTDOWN:
        return false;

    default:
        InterlockedIncrement64(&o->ostalih);
        break;
    }
    return true;
}

}  // namespace

void PrivremenaObrada_Inicijalizuj(PrivremenaObrada* o, bool ispis)
{
    memset(o, 0, sizeof(PrivremenaObrada));
    o->ispis = ispis;
    o->stanje_roditelja = static_cast<LONG>(StanjeRegistracije::NEPOVEZAN);
    o->roditelj = {INVALID_SOCKET, 0};
}

unsigned __stdcall PrivremenaObrada_Petlja(void* okruzenje)
{
    ObradaOkruzenje* okr = static_cast<ObradaOkruzenje*>(okruzenje);
    PrivremenaObrada* o = static_cast<PrivremenaObrada*>(okr->stanje);
    for (;;) {
        Poruka p;
        const IshodReda ishod = Red_Uzmi(okr->ulaz, &p, INFINITE);
        if (ishod != IshodReda::Preuzeto || !Obradi(okr, o, p)) {
            break;
        }
    }
    Red_Zatvori(okr->izlaz);  // korak 3 gašenja
    return 0;
}

StanjeRegistracije PrivremenaObrada_StanjeRoditelja(PrivremenaObrada* o)
{
    return static_cast<StanjeRegistracije>(InterlockedCompareExchange(&o->stanje_roditelja, 0, 0));
}
