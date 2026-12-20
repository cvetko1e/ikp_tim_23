#include "platforma.h"

#include "izvor_stanje.h"

#include "konstante.h"

#include <assert.h>
#include <stdio.h>

/// Beleži grešku protokola zbog koje se veza prekida.
static IzvorIshod GreskaProtokola(IzvorStanje* s)
{
    ++s->brojaci.gresaka_protokola;
    return IzvorIshod::PREKINI;
}

/// Broji prekršaj ako je zauzeto više od ukupne snage. U Debug verziji prekida program.
static void Proveri(IzvorStanje* s)
{
    if (IzvorStanje_Zauzeto(s) > s->ukupno) {
        ++s->brojaci.prekrsaja;
        assert(!"Izvor je dodelio vise od ukupne snage");
    }
}

/// Upisuje u karantin iznos koji to čeka. Ako nema memorije, iznos ostaje zauzet, a upis se
/// ponavlja na sledeći IzvorStanje_Tick. Karantin tada traje duže, nikad kraće.
static void PrebaciUKarantin(IzvorStanje* s, uint64_t sada_ms)
{
    if (s->ceka_karantin > 0 &&
        Karantin_Dodaj(&s->karantin, static_cast<SnagaW>(s->ceka_karantin), sada_ms)) {
        s->ceka_karantin = 0;
    }
}

bool IzvorStanje_Inicijalizuj(IzvorStanje* s, SnagaW ukupno)
{
    *s = {};
    if (!Stablo_Inicijalizuj(&s->stablo)) {
        return false;
    }
    Karantin_Inicijalizuj(&s->karantin, Konst::KARANTIN_MS);
    s->ukupno = ukupno;
    return true;
}

void IzvorStanje_Oslobodi(IzvorStanje* s)
{
    Stablo_Oslobodi(&s->stablo);
    Karantin_Oslobodi(&s->karantin);
    *s = {};
}

IzvorIshod IzvorStanje_Registruj(IzvorStanje* s, const Poruka* p, Poruka* odgovor)
{
    const TeloRegister* reg = &p->telo.reg;
    if (p->tip != TipPoruke::REGISTER || reg->tip_klijenta != Uloga::AGREGATOR ||
        reg->id < Konst::ID_AGREGATORA_MIN || reg->id > Konst::ID_AGREGATORA_MAX) {
        return GreskaProtokola(s);
    }

    *odgovor = Poruka_Napravi(TipPoruke::REGISTER_ACK);
    odgovor->telo.ack.parent_id = Konst::ID_IZVORA;
    if (s->koren_povezan) {
        ++s->brojaci.odbijenih_registracija;
        odgovor->telo.ack.status = StatusRegistracije::DUPLI_ID;
        return IzvorIshod::ODGOVORI_PREKINI;
    }
    odgovor->telo.ack.status = StatusRegistracije::PRIHVACEN;
    s->koren_povezan = true;
    s->koren_id = reg->id;
    s->poslednji_req_id = 0;
    return IzvorIshod::ODGOVORI;
}

/// POWER_REQ: odobrava ako iznos staje u slobodnu snagu, inače odmah odbija.
static IzvorIshod ObradiPowerReq(IzvorStanje* s, const Poruka* p, uint64_t sada_ms, Poruka* odgovor)
{
    const TeloPowerReq* req = &p->telo.req;
    if (req->req_id <= s->poslednji_req_id) {
        return GreskaProtokola(s);
    }
    s->poslednji_req_id = req->req_id;

    // Karantin je možda istekao posle poslednje redovne provere. Odluka važi za ovaj trenutak.
    IzvorStanje_Tick(s, sada_ms);
    Razlog razlog = Razlog::OK;
    if (req->snaga == 0 || IzvorStanje_Zauzeto(s) + req->snaga > s->ukupno) {
        razlog = Razlog::BUDZET;
    } else if (p->vreme_prijema_ms + req->rok_ms < sada_ms) {
        razlog = Razlog::ROK;
    }
    const bool odobreno = razlog == Razlog::OK;
    if (odobreno) {
        s->dodeljeno += req->snaga;
    }
    ++(odobreno ? s->brojaci.odobreno : s->brojaci.odbijeno);

    *odgovor = Poruka_Napravi(TipPoruke::POWER_RESP);
    odgovor->telo.resp.req_id = req->req_id;
    odgovor->telo.resp.odobreno = odobreno ? 1 : 0;
    odgovor->telo.resp.razlog = razlog;
    odgovor->telo.resp.snaga = odobreno ? req->snaga : 0;
    return IzvorIshod::ODGOVORI;
}

/// RELEASE: koren je agregator, pa vraća zbirni višak (req_id = 0), najviše koliko ima.
static IzvorIshod ObradiRelease(IzvorStanje* s, const TeloRelease* rel)
{
    if (rel->req_id != 0 || rel->snaga == 0 || rel->snaga > s->dodeljeno) {
        return GreskaProtokola(s);
    }
    s->dodeljeno -= rel->snaga;
    return IzvorIshod::NASTAVI;
}

/// STATUS bilo kog čvora u stablu; koren ga prosleđuje nepromenjenog. Direktno ispod Izvora sme da
/// bude samo koren, i koren samo tu.
static IzvorIshod ObradiStatus(IzvorStanje* s, const TeloStatus* status, uint64_t sada_ms)
{
    const bool je_koren = status->id == s->koren_id;
    const bool ispod_izvora = status->parent_id == Konst::ID_IZVORA;
    if (status->id > Konst::ID_AGREGATORA_MAX || status->parent_id > Konst::ID_AGREGATORA_MAX ||
        je_koren != ispod_izvora ||
        !Stablo_Azuriraj(&s->stablo, status, sada_ms)) {
        ++s->brojaci.gresaka_protokola;
    }
    return IzvorIshod::NASTAVI;
}

IzvorIshod IzvorStanje_Obradi(IzvorStanje* s, const Poruka* p, uint64_t sada_ms, Poruka* odgovor)
{
    IzvorIshod ishod = IzvorIshod::PREKINI;
    if (s->koren_povezan && p->tip == TipPoruke::POWER_REQ) {
        ishod = ObradiPowerReq(s, p, sada_ms, odgovor);
    } else if (s->koren_povezan && p->tip == TipPoruke::RELEASE) {
        ishod = ObradiRelease(s, &p->telo.rel);
    } else if (s->koren_povezan && p->tip == TipPoruke::STATUS) {
        ishod = ObradiStatus(s, &p->telo.status, sada_ms);
    } else {
        ishod = GreskaProtokola(s);  // pogrešan smer, drugi REGISTER ili interna poruka
    }
    Proveri(s);
    return ishod;
}

void IzvorStanje_PrekidKorena(IzvorStanje* s, uint64_t sada_ms)
{
    if (!s->koren_povezan) {
        return;
    }
    s->koren_povezan = false;
    s->koren_id = 0;
    ++s->brojaci.prekida;
    s->ceka_karantin += s->dodeljeno;
    s->dodeljeno = 0;
    PrebaciUKarantin(s, sada_ms);
    Proveri(s);
}

void IzvorStanje_Tick(IzvorStanje* s, uint64_t sada_ms)
{
    PrebaciUKarantin(s, sada_ms);
    Karantin_SkiniIstekle(&s->karantin, sada_ms);
}

uint64_t IzvorStanje_Zauzeto(const IzvorStanje* s)
{
    return s->dodeljeno + s->ceka_karantin + Karantin_Ukupno(&s->karantin);
}

size_t IzvorStanje_Prikaz(const IzvorStanje* s, uint64_t sada_ms, char* tekst, size_t kapacitet)
{
    char koren[32] = "nije povezan";
    if (s->koren_povezan) {
        snprintf(koren, sizeof(koren), "agregator %u", s->koren_id);
    }
    // Zauzeto nikad ne prelazi ukupno, pa svi iznosi staju u SnagaW.
    const SnagaW dodeljeno = static_cast<SnagaW>(s->dodeljeno);
    const SnagaW zauzeto = static_cast<SnagaW>(IzvorStanje_Zauzeto(s));
    const SnagaW karantin = zauzeto - dodeljeno;
    const SnagaW slobodno = s->ukupno - zauzeto;
    const int n = snprintf(tekst, kapacitet,
                           "Izvor: ukupno=%u.%03u dodeljeno=%u.%03u karantin=%u.%03u "
                           "slobodno=%u.%03u kW, koren: %s\n",
                           s->ukupno / 1000, s->ukupno % 1000, dodeljeno / 1000, dodeljeno % 1000,
                           karantin / 1000, karantin % 1000, slobodno / 1000, slobodno % 1000,
                           koren);
    const size_t red = n > 0 ? static_cast<size_t>(n) : 0;
    const bool staje = red < kapacitet;
    return red + Stablo_Prikaz(&s->stablo, sada_ms, staje ? tekst + red : nullptr,
                               staje ? kapacitet - red : 0);
}
