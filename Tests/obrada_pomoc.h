#pragma once
/**
 * @file obrada_pomoc.h
 * Zajedničke pomoćne funkcije za test_obrada.cpp i test_prekidi.cpp.
 */

#include "konstante.h"
#include "obrada.h"

// Testovi rade bez mreže i niti: događaj i vreme zadaje test, a odgovori se čitaju iz izlaznog
// reda. Vreme je broj, pa rokovi ne traže stvarno čekanje.

const uint64_t T0 = 1000000;
const uint32_t ID_CVORA = 7;

const IdVeze RODITELJ = {10, 1};
const IdVeze UREDJAJ_A = {20, 2};
const IdVeze UREDJAJ_B = {30, 3};
const IdVeze DETE = {40, 4};

/// Čvor sa svojim izlaznim redom i satom.
struct Ispitni {
    Obrada   o;
    Red      izlaz;
    uint64_t sada;
};

inline bool Pripremi(Ispitni* c, SnagaW budzet, uint32_t prag_procenat)
{
    const ObradaPodesavanja pod = {ID_CVORA, budzet, prag_procenat, 1000};
    c->sada = T0;
    if (!Obrada_Inicijalizuj(&c->o, &pod)) {
        return false;
    }
    if (!Red_Inicijalizuj(&c->izlaz, 64, 65536)) {
        Obrada_Oslobodi(&c->o);
        return false;
    }
    return true;
}

inline void Oslobodi(Ispitni* c)
{
    Obrada_Oslobodi(&c->o);
    Red_Oslobodi(&c->izlaz);
}

inline void Obradi(Ispitni* c, Poruka* p, const IdVeze& veza)
{
    p->veza = veza;
    p->vreme_prijema_ms = c->sada;
    Obrada_Obradi(&c->o, p, c->sada, &c->izlaz);
}

inline void Dogadjaj(Ispitni* c, TipPoruke tip, const IdVeze& veza)
{
    Poruka p = Poruka_Napravi(tip);
    Obradi(c, &p, veza);
}

inline void Registruj(Ispitni* c, const IdVeze& veza, Uloga uloga, uint32_t id, SnagaW budzet)
{
    Poruka p = Poruka_Napravi(TipPoruke::REGISTER);
    p.telo.reg.tip_klijenta = uloga;
    p.telo.reg.id = id;
    p.telo.reg.budzet = budzet;
    Obradi(c, &p, veza);
}

inline void Ack(Ispitni* c, const IdVeze& veza, StatusRegistracije status, uint32_t parent_id)
{
    Poruka p = Poruka_Napravi(TipPoruke::REGISTER_ACK);
    p.telo.ack.status = status;
    p.telo.ack.parent_id = parent_id;
    Obradi(c, &p, veza);
}

inline void Zatrazi(Ispitni* c, const IdVeze& veza, uint32_t req_id, SnagaW snaga, uint32_t rok_ms)
{
    Poruka p = Poruka_Napravi(TipPoruke::POWER_REQ);
    p.telo.req.req_id = req_id;
    p.telo.req.snaga = snaga;
    p.telo.req.rok_ms = rok_ms;
    Obradi(c, &p, veza);
}

inline void Odgovor(Ispitni* c, uint32_t req_id, SnagaW odobreno)
{
    Poruka p = Poruka_Napravi(TipPoruke::POWER_RESP);
    p.telo.resp.req_id = req_id;
    p.telo.resp.odobreno = odobreno > 0 ? 1 : 0;
    p.telo.resp.razlog = odobreno > 0 ? Razlog::OK : Razlog::BUDZET;
    p.telo.resp.snaga = odobreno;
    Obradi(c, &p, RODITELJ);
}

inline void Vrati(Ispitni* c, const IdVeze& veza, uint32_t req_id, SnagaW snaga)
{
    Poruka p = Poruka_Napravi(TipPoruke::RELEASE);
    p.telo.rel.req_id = req_id;
    p.telo.rel.snaga = snaga;
    Obradi(c, &p, veza);
}

inline bool Prazan(Ispitni* c)
{
    return Red_Broj(&c->izlaz) == 0;
}

inline void IsprazniIzlaz(Ispitni* c)
{
    Poruka p;
    while (Red_Uzmi(&c->izlaz, &p, 0) == IshodReda::Preuzeto) {
    }
}

/// Da li je sledeća izlazna poruka datog tipa i za datu vezu. Poruka se kopira u *p.
inline bool Sledeca(Ispitni* c, TipPoruke tip, const IdVeze& veza, Poruka* p)
{
    return Red_Uzmi(&c->izlaz, p, 0) == IshodReda::Preuzeto && p->tip == tip &&
           p->veza.soket == veza.soket && p->veza.broj == veza.broj;
}

/// Sledeća poruka je odgovor klijentu sa datim razlogom (OK = odobreno ceo iznos `snaga`).
inline bool Odgovoreno(Ispitni* c, const IdVeze& veza, uint32_t req_id, Razlog razlog, SnagaW snaga)
{
    Poruka p;
    return Sledeca(c, TipPoruke::POWER_RESP, veza, &p) && p.telo.resp.req_id == req_id &&
           p.telo.resp.razlog == razlog && p.telo.resp.snaga == snaga &&
           p.telo.resp.odobreno == (razlog == Razlog::OK ? 1 : 0);
}

/// Sledeća poruka je upit roditelju.
inline bool Upitano(Ispitni* c, uint32_t up_req_id, SnagaW snaga, uint32_t rok_ms)
{
    Poruka p;
    return Sledeca(c, TipPoruke::POWER_REQ, RODITELJ, &p) && p.telo.req.req_id == up_req_id &&
           p.telo.req.snaga == snaga && p.telo.req.rok_ms == rok_ms;
}

/// Sledeća poruka je povrat viška roditelju.
inline bool Vraceno(Ispitni* c, SnagaW snaga)
{
    Poruka p;
    return Sledeca(c, TipPoruke::RELEASE, RODITELJ, &p) && p.telo.rel.req_id == 0 &&
           p.telo.rel.snaga == snaga;
}

/// Očekivano stanje, uz potpunu proveru invarijanti i u Release verziji.
inline bool Stanje(Ispitni* c, uint64_t H, uint64_t U, uint64_t R, uint64_t W)
{
    return c->o.H == H && c->o.U == U && c->o.R == R && c->o.W == W &&
           c->o.brojaci.prekrsaja == 0 && Obrada_ProveriInvarijante(&c->o);
}

/// Čvor sa potvrđenim roditeljem, uređajima A i B i podređenim agregatorom. Izlaz je prazan.
inline bool PripremiPovezan(Ispitni* c, SnagaW budzet, uint32_t prag_procenat)
{
    if (!Pripremi(c, budzet, prag_procenat)) {
        return false;
    }
    Dogadjaj(c, TipPoruke::PARENT_UP, RODITELJ);
    Ack(c, RODITELJ, StatusRegistracije::PRIHVACEN, 3);
    Registruj(c, UREDJAJ_A, Uloga::UREDJAJ, 1001, 0);
    Registruj(c, UREDJAJ_B, Uloga::UREDJAJ, 1002, 0);
    Registruj(c, DETE, Uloga::AGREGATOR, 9, 50000);
    IsprazniIzlaz(c);
    return c->o.br_uredjaja == 2 && c->o.br_dece == 1;
}
