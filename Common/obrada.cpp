#include "platforma.h"

#include "obrada.h"

#include "konstante.h"

#include <assert.h>

// ---------------------------------------------------------------------------------------------
// Pomoćne funkcije
// ---------------------------------------------------------------------------------------------

/// Da li su dva identiteta ista veza.
static bool IstaVeza(const IdVeze& a, const IdVeze& b)
{
    return a.soket == b.soket && a.broj == b.broj;
}

/// Da li je `veza` potvrđena veza ka roditelju.
static bool JeAktivanRoditelj(const Obrada* o, const IdVeze& veza)
{
    return o->stanje_roditelja == StanjeRegistracije::AKTIVNA && IstaVeza(veza, o->roditelj);
}

/// Stavlja poruku za vezu u izlazni red. Ako nema memorije za proširenje reda, ponavlja upis, jer
/// bi izgubljen odgovor ostavio klijenta bez odluke, a izgubljen RELEASE roditelja sa zauzetom
/// snagom. Odustaje samo ako je red zatvoren, tj. ako se program gasi.
static void Posalji(Red* izlaz, Poruka* p, const IdVeze& veza)
{
    p->veza = veza;
    while (!Red_Stavi(izlaz, p) && !Red_JeZatvoren(izlaz)) {
        Sleep(10);
    }
}

/// Klijent sa date veze, ili nullptr ako se nije registrovao. Broj veze odvaja zakasnele poruke
/// stare veze od nove veze sa istim soketom.
static Klijent* NadjiKlijenta(const Obrada* o, const IdVeze& veza)
{
    Klijent* k = static_cast<Klijent*>(HashMap_Nadji(&o->klijenti, veza.soket));
    return k != nullptr && IstaVeza(k->veza, veza) ? k : nullptr;
}

/// Označava klijenta čija se veza prekida. Od tada se ne broji i ne zauzima svoj ID, a njegova
/// snaga ostaje u U do DISCONNECT-a.
static void Iskljuci(Obrada* o, Klijent* k)
{
    k->iskljucen = true;
    --(k->uloga == Uloga::UREDJAJ ? o->br_uredjaja : o->br_dece);
}

/// Šalje konačan odgovor na zahtev i beleži ga u trag.
static void Odgovori(Obrada* o, const ZahtevKlijenta* z, Razlog razlog, uint64_t sada_ms,
                     Red* izlaz)
{
    const bool odobreno = razlog == Razlog::OK;
    ++(odobreno ? o->brojaci.odobreno : o->brojaci.odbijeno);

    const ZapisTraga zapis = {sada_ms, z->id_klijenta, z->req_id, z->snaga,
                              razlog,  z->cekao,       z->up_req_id};
    Trag_Dodaj(&o->trag, &zapis);

    Poruka p = Poruka_Napravi(TipPoruke::POWER_RESP);
    p.telo.resp.req_id = z->req_id;
    p.telo.resp.odobreno = odobreno ? 1 : 0;
    p.telo.resp.razlog = razlog;
    p.telo.resp.snaga = odobreno ? z->snaga : 0;
    Posalji(izlaz, &p, z->veza);
}

/// Upisuje odobrenje u U, HM1 i, za uređaj, HM2. Vraća false ako nema memorije; tada se stanje ne
/// menja.
static bool Dodeli(Obrada* o, const ZahtevKlijenta* z)
{
    Klijent* k = NadjiKlijenta(o, z->veza);
    if (k == nullptr) {
        return false;
    }
    if (k->uloga == Uloga::UREDJAJ &&
        HashMap_Dodaj(&o->odobrenja, HashMap_SloziKljuc(z->veza.broj, z->req_id), &z->snaga) ==
            nullptr) {
        return false;
    }
    k->odobreno += z->snaga;
    o->U += z->snaga;
    return true;
}

/// Odobrava zahtev koji staje u H. Ako odobrenje ne može da se upiše, zahtev se odbija, jer bi
/// snaga bez zapisa bila izgubljena.
static void Odobri(Obrada* o, const ZahtevKlijenta* z, uint64_t sada_ms, Red* izlaz)
{
    Odgovori(o, z, Dodeli(o, z) ? Razlog::OK : Razlog::BUDZET, sada_ms, izlaz);
}

/// Šalje roditelju upit za `deficit` zbog zahteva `z` i upisuje njegov up_req_id. Vraća razlog
/// odbijanja ako upit ne sme da se pošalje; tada se stanje ne menja.
static Razlog PosaljiUpit(Obrada* o, ZahtevKlijenta* z, uint64_t deficit, uint64_t sada_ms,
                          Red* izlaz)
{
    if (o->stanje_roditelja != StanjeRegistracije::AKTIVNA) {
        return Razlog::BEZ_RODITELJA;
    }
    // Provera ide pre oduzimanja, jer su vrednosti neoznačene.
    const uint64_t preostalo = z->rok_ms > sada_ms ? z->rok_ms - sada_ms : 0;
    if (preostalo < 2 * Konst::MARGINA_MS) {
        return Razlog::ROK;
    }

    const UpitNavise upit = {static_cast<SnagaW>(deficit), z->rok_ms};
    const uint32_t up_req_id = o->poslednji_up_req_id + 1;
    if (HashMap_Dodaj(&o->upiti, up_req_id, &upit) == nullptr) {
        return Razlog::BUDZET;
    }
    o->poslednji_up_req_id = up_req_id;
    o->R += deficit;
    z->up_req_id = up_req_id;
    ++o->brojaci.upita;

    Poruka p = Poruka_Napravi(TipPoruke::POWER_REQ);
    p.telo.req.req_id = up_req_id;
    p.telo.req.snaga = upit.trazeno;
    p.telo.req.rok_ms = static_cast<uint32_t>(preostalo - Konst::MARGINA_MS);
    Posalji(izlaz, &p, o->roditelj);
    return Razlog::OK;
}

/// Vadi zahtev iz liste čekanja i umanjuje W.
static ZahtevKlijenta IzvadiIzListe(Obrada* o, ListaCvor* cvor)
{
    ZahtevKlijenta z;
    Lista_Ukloni(&o->cekanje, cvor, &z);
    o->W -= z.snaga;
    return z;
}

/// Uklanja iz liste čekanja sve zahteve jedne veze, bez odgovora.
static void UkloniZahteve(Obrada* o, const IdVeze& veza)
{
    ListaCvor* cvor = Lista_Prvi(&o->cekanje);
    while (cvor != nullptr) {
        ListaCvor* sledeci = Lista_Sledeci(cvor);
        if (IstaVeza(static_cast<const ZahtevKlijenta*>(Lista_Vrednost(cvor))->veza, veza)) {
            IzvadiIzListe(o, cvor);
        }
        cvor = sledeci;
    }
}

/// Prolazi listu čekanja posle svake promene raspoložive snage. Od početka odobrava redom dok
/// prvi zahtev staje u H, a zatim sa kraja odbija ono što više nije pokriveno ni sa H ni sa R.
static void ObradiListu(Obrada* o, uint64_t sada_ms, Red* izlaz)
{
    ListaCvor* prvi = Lista_Prvi(&o->cekanje);
    while (prvi != nullptr) {
        const ZahtevKlijenta* ceka = static_cast<const ZahtevKlijenta*>(Lista_Vrednost(prvi));
        const bool istekao = ceka->rok_ms < sada_ms;
        if (!istekao && o->U + ceka->snaga > o->H) {
            break;
        }
        const ZahtevKlijenta z = IzvadiIzListe(o, prvi);
        if (istekao) {
            Odgovori(o, &z, Razlog::ROK, sada_ms, izlaz);
        } else {
            Odobri(o, &z, sada_ms, izlaz);
        }
        prvi = Lista_Prvi(&o->cekanje);
    }

    while (Lista_Broj(&o->cekanje) > 0 && o->U + o->W > o->H + o->R) {
        const ZahtevKlijenta z = IzvadiIzListe(o, Lista_Poslednji(&o->cekanje));
        Odgovori(o, &z, Razlog::ODOZGO, sada_ms, izlaz);
    }
}

/// Vraća roditelju sav višak ako niko ne čeka, a slobodne snage ima više od praga. H se umanjuje
/// u istom koraku, pa čvor taj iznos više ne može da dodeli.
static void VratiVisak(Obrada* o, Red* izlaz)
{
    const uint64_t prag = static_cast<uint64_t>(o->pod.budzet) * o->pod.prag_viska_procenat / 100;
    const uint64_t visak = o->H - o->U;
    if (o->stanje_roditelja != StanjeRegistracije::AKTIVNA || Lista_Broj(&o->cekanje) > 0 ||
        visak <= prag) {
        return;
    }
    o->H -= visak;
    Poruka p = Poruka_Napravi(TipPoruke::RELEASE);
    p.telo.rel.req_id = 0;
    p.telo.rel.snaga = static_cast<SnagaW>(visak);
    Posalji(izlaz, &p, o->roditelj);
}

/// Beleži grešku protokola i traži prekid te veze. Klijent ostaje u HM1 do DISCONNECT-a, ali se
/// njegove poruke do tada odbacuju, a zahtevi koji čekaju odmah uklanjaju, da ne bi dobili snagu.
/// Upiti roditelju poslati zbog njih ostaju. `k` je nullptr ako veza nije registrovana.
static void PrekiniZbogGreske(Obrada* o, Klijent* k, const IdVeze& veza, uint64_t sada_ms,
                              Red* izlaz)
{
    ++o->brojaci.gresaka_protokola;
    Poruka p = Poruka_Napravi(TipPoruke::PREKINI);
    Posalji(izlaz, &p, veza);
    if (k != nullptr) {
        Iskljuci(o, k);
        UkloniZahteve(o, veza);
        ObradiListu(o, sada_ms, izlaz);
        VratiVisak(o, izlaz);
    }
}

// ---------------------------------------------------------------------------------------------
// Registracija
// ---------------------------------------------------------------------------------------------

/// Da li ID pripada opsegu uloge i da li je budžet uređaja 0 (protokol to ne proverava).
static bool IspravnaRegistracija(const TeloRegister* reg)
{
    if (reg->tip_klijenta == Uloga::UREDJAJ) {
        return reg->id >= Konst::ID_UREDJAJA_MIN && reg->budzet == 0;
    }
    return reg->tip_klijenta == Uloga::AGREGATOR && reg->id >= Konst::ID_AGREGATORA_MIN &&
           reg->id <= Konst::ID_AGREGATORA_MAX;
}

/// Podatak za TraziId.
struct TrazeniId {
    uint32_t id;
    bool     postoji;
};

/// Posetilac HM1: da li neki klijent već ima traženi ID. Klijent čija se veza prekida sme odmah
/// ponovo da se prijavi, i pre nego što stigne DISCONNECT stare veze.
static HashMapAkcija TraziId(uint64_t, void* vrednost, void* kontekst)
{
    TrazeniId* t = static_cast<TrazeniId*>(kontekst);
    const Klijent* k = static_cast<const Klijent*>(vrednost);
    if (k->id == t->id && !k->iskljucen) {
        t->postoji = true;
    }
    return HashMapAkcija::ZADRZI;
}

/// REGISTER od deteta. Dupli ID dobija odbijanje i prekid nove veze, a postojeća ostaje.
static void ObradiRegister(Obrada* o, const Poruka* p, uint64_t sada_ms, Red* izlaz)
{
    if (IstaVeza(p->veza, o->roditelj)) {
        ++o->brojaci.gresaka_protokola;  // roditelj ne može da bude i dete na istoj vezi
        return;
    }
    Klijent* postojeci = NadjiKlijenta(o, p->veza);
    if (postojeci != nullptr && postojeci->iskljucen) {
        return;
    }
    if (postojeci != nullptr) {
        PrekiniZbogGreske(o, postojeci, p->veza, sada_ms, izlaz);
        return;
    }

    const bool ispravna = IspravnaRegistracija(&p->telo.reg);
    TrazeniId trazeni = {p->telo.reg.id, p->telo.reg.id == o->pod.id};
    if (ispravna) {
        HashMap_Obidji(&o->klijenti, TraziId, &trazeni);
    }

    // U ulaznom redu mogu već biti sledeći REGISTER i zahtevi iste veze.
    // I odbijena veza ostaje u HM1 do DISCONNECT, bez dodele, brojanja i zauzimanja ID-ja.
    const Klijent k = {p->veza, p->telo.reg.tip_klijenta, p->telo.reg.id, 0, 0,
                       !ispravna || trazeni.postoji};
    if (HashMap_Dodaj(&o->klijenti, p->veza.soket, &k) == nullptr) {
        Poruka prekini = Poruka_Napravi(TipPoruke::PREKINI);
        Posalji(izlaz, &prekini, p->veza);
        return;
    }
    if (!ispravna) {
        PrekiniZbogGreske(o, nullptr, p->veza, sada_ms, izlaz);
        return;
    }
    if (!k.iskljucen) {
        ++(k.uloga == Uloga::UREDJAJ ? o->br_uredjaja : o->br_dece);
    }

    Poruka ack = Poruka_Napravi(TipPoruke::REGISTER_ACK);
    ack.telo.ack.status =
        trazeni.postoji ? StatusRegistracije::DUPLI_ID : StatusRegistracije::PRIHVACEN;
    ack.telo.ack.parent_id = o->pod.id;
    Posalji(izlaz, &ack, p->veza);
    if (trazeni.postoji) {
        Poruka prekini = Poruka_Napravi(TipPoruke::PREKINI);
        Posalji(izlaz, &prekini, p->veza);
    }
}

/// PARENT_UP: veza postoji, ali čeka REGISTER_ACK. H i R su tada 0.
static void ObradiParentUp(Obrada* o, const Poruka* p)
{
    o->roditelj = p->veza;
    o->stanje_roditelja = StanjeRegistracije::CEKA_ACK;
}

/// REGISTER_ACK: tek uspešan odgovor na trenutnoj vezi dozvoljava upite, RELEASE i STATUS.
static void ObradiRegisterAck(Obrada* o, const Poruka* p)
{
    if (o->stanje_roditelja != StanjeRegistracije::CEKA_ACK || !IstaVeza(p->veza, o->roditelj)) {
        return;  // zakasneli odgovor stare veze
    }
    if (p->telo.ack.status == StatusRegistracije::PRIHVACEN) {
        o->parent_id = p->telo.ack.parent_id;
        o->stanje_roditelja = StanjeRegistracije::AKTIVNA;
    } else {
        ++o->brojaci.odbijenih_registracija;
        // Novi ACK važi tek posle novog PARENT_UP. PARENT_DOWN i dalje prepoznaje ovu vezu.
        o->stanje_roditelja = StanjeRegistracije::NEPOVEZAN;
    }
}

// ---------------------------------------------------------------------------------------------
// Zahtevi i vraćanje snage
// ---------------------------------------------------------------------------------------------

/// POWER_REQ od klijenta: odobrava iz H, stavlja u listu čekanja ili odbija.
static void ObradiPowerReq(Obrada* o, Klijent* k, const Poruka* p, uint64_t sada_ms, Red* izlaz)
{
    const TeloPowerReq* req = &p->telo.req;
    if (req->req_id <= k->poslednji_req_id) {
        PrekiniZbogGreske(o, k, k->veza, sada_ms, izlaz);
        return;
    }
    k->poslednji_req_id = req->req_id;

    ZahtevKlijenta z = {k->veza, k->id, req->req_id, req->snaga,
                        p->vreme_prijema_ms + req->rok_ms, 0, false};
    const uint64_t potrebno = o->U + o->W + z.snaga;
    if (z.snaga == 0 || potrebno > o->pod.budzet) {
        Odgovori(o, &z, Razlog::BUDZET, sada_ms, izlaz);
        return;
    }
    if (z.rok_ms < sada_ms) {
        Odgovori(o, &z, Razlog::ROK, sada_ms, izlaz);
        return;
    }
    if (potrebno <= o->H) {
        Odobri(o, &z, sada_ms, izlaz);
        return;
    }

    // Upit naviše traži samo ono što ne pokrivaju ni H ni ranije poslati upiti.
    const uint64_t pokriveno = o->H + o->R;
    Razlog razlog = Razlog::OK;
    if (potrebno > pokriveno) {
        razlog = PosaljiUpit(o, &z, potrebno - pokriveno, sada_ms, izlaz);
    }
    if (razlog == Razlog::OK) {
        z.cekao = true;
        if (Lista_DodajNaKraj(&o->cekanje, &z) != nullptr) {
            o->W += z.snaga;
            return;
        }
        // Nema memorije. Ako je upit već poslat, njegov odgovor se vraća kao višak.
        razlog = Razlog::BUDZET;
    }
    Odgovori(o, &z, razlog, sada_ms, izlaz);
}

/// Da li se polja odgovora slažu: odobrenje nosi razlog OK i iznos od 1 do `trazeno` (sme i manje
/// od traženog), a odbijanje drugi razlog i iznos 0. Protokol to ne proverava.
static bool IspravanOdgovor(const TeloPowerResp* resp, SnagaW trazeno)
{
    if (resp->odobreno == 0) {
        return resp->razlog != Razlog::OK && resp->snaga == 0;
    }
    return resp->razlog == Razlog::OK && resp->snaga > 0 && resp->snaga <= trazeno;
}

/// POWER_RESP od roditelja: skida upit iz R tačno jednom i raspoređuje dobijenu snagu.
static void ObradiPowerResp(Obrada* o, const Poruka* p, uint64_t sada_ms, Red* izlaz)
{
    const TeloPowerResp* resp = &p->telo.resp;
    UpitNavise upit;
    if (!HashMap_Ukloni(&o->upiti, resp->req_id, &upit)) {
        ++o->brojaci.gresaka_protokola;  // nepoznat ili ponovljen odgovor ne menja budžet
        return;
    }
    o->R -= upit.trazeno;
    if (IspravanOdgovor(resp, upit.trazeno)) {
        o->H += resp->snaga;
    } else {
        // Ne zna se šta je roditelj upisao, a više od traženog bi probilo i B. Prekid veze vraća
        // obe strane na nulu, a čvor je već sada bez roditelja, da ne bi slao upite na vezu koja
        // se gasi.
        PrekiniZbogGreske(o, nullptr, o->roditelj, sada_ms, izlaz);
        o->stanje_roditelja = StanjeRegistracije::NEPOVEZAN;
    }
    ObradiListu(o, sada_ms, izlaz);
    VratiVisak(o, izlaz);
}

/// RELEASE: uređaj vraća jedno odobrenje, a agregator zbirni višak. Nepoznat ili ponovljen
/// RELEASE uređaja nema dejstvo, a povrat agregatora veći od njegove dodele je greška protokola.
static void ObradiRelease(Obrada* o, Klijent* k, const Poruka* p, uint64_t sada_ms, Red* izlaz)
{
    const TeloRelease* rel = &p->telo.rel;
    SnagaW iznos = 0;
    if (k->uloga == Uloga::UREDJAJ) {
        // Iznosu iz poruke se ne veruje.
        if (!HashMap_Ukloni(&o->odobrenja, HashMap_SloziKljuc(k->veza.broj, rel->req_id), &iznos)) {
            return;
        }
    } else {
        if (rel->req_id != 0 || rel->snaga == 0 || rel->snaga > k->odobreno) {
            PrekiniZbogGreske(o, k, k->veza, sada_ms, izlaz);
            return;
        }
        iznos = rel->snaga;
    }
    k->odobreno -= iznos;
    o->U -= iznos;
    ObradiListu(o, sada_ms, izlaz);
    VratiVisak(o, izlaz);
}

// ---------------------------------------------------------------------------------------------
// STATUS
// ---------------------------------------------------------------------------------------------

/// Broj za uint16 polje STATUS-a.
static uint16_t U16(uint32_t broj)
{
    return static_cast<uint16_t>(broj < UINT16_MAX ? broj : UINT16_MAX);
}

/// Šalje roditelju stanje ovog čvora.
static void PosaljiStatus(const Obrada* o, Red* izlaz)
{
    Poruka p = Poruka_Napravi(TipPoruke::STATUS);
    TeloStatus* s = &p.telo.status;
    s->id = o->pod.id;
    s->parent_id = o->parent_id;
    s->B = o->pod.budzet;
    s->H = static_cast<SnagaW>(o->H);
    s->U = static_cast<SnagaW>(o->U);
    s->R = static_cast<SnagaW>(o->R);
    s->W = static_cast<SnagaW>(o->W);
    s->br_uredjaja = U16(o->br_uredjaja);
    s->br_dece = U16(o->br_dece);
    Posalji(izlaz, &p, o->roditelj);
}

/// TICK: na svakih 10 šalje STATUS, ako je veza ka roditelju potvrđena.
static void ObradiTick(Obrada* o, Red* izlaz)
{
    if (++o->tickova < Konst::STATUS_SVAKIH_TICK) {
        return;
    }
    o->tickova = 0;
    if (o->stanje_roditelja == StanjeRegistracije::AKTIVNA) {
        PosaljiStatus(o, izlaz);
    }
}

/// STATUS iz podstabla ide naviše nepromenjen, da Izvor vidi pravi id i parent_id.
static void ObradiStatus(Obrada* o, Klijent* k, const Poruka* p, uint64_t sada_ms, Red* izlaz)
{
    if (k->uloga != Uloga::AGREGATOR) {
        PrekiniZbogGreske(o, k, k->veza, sada_ms, izlaz);
    } else if (o->stanje_roditelja == StanjeRegistracije::AKTIVNA) {
        Poruka kopija = *p;
        Posalji(izlaz, &kopija, o->roditelj);
    }
}

// ---------------------------------------------------------------------------------------------
// Invarijante
// ---------------------------------------------------------------------------------------------

/// Zbirovi iz hash mapa, za poređenje sa U i R.
struct Zbirovi {
    uint64_t odobreno_uredjajima;   ///< HM1
    uint64_t odobreno_agregatorima; ///< HM1
    uint64_t odobrenja;             ///< HM2
    uint64_t upiti;                 ///< HM3
};

/// Posetilac HM1.
static HashMapAkcija SaberiKlijenta(uint64_t, void* vrednost, void* kontekst)
{
    const Klijent* k = static_cast<const Klijent*>(vrednost);
    Zbirovi* z = static_cast<Zbirovi*>(kontekst);
    (k->uloga == Uloga::UREDJAJ ? z->odobreno_uredjajima : z->odobreno_agregatorima) += k->odobreno;
    return HashMapAkcija::ZADRZI;
}

/// Posetilac HM2.
static HashMapAkcija SaberiOdobrenje(uint64_t, void* vrednost, void* kontekst)
{
    static_cast<Zbirovi*>(kontekst)->odobrenja += *static_cast<const SnagaW*>(vrednost);
    return HashMapAkcija::ZADRZI;
}

/// Posetilac HM3.
static HashMapAkcija SaberiUpit(uint64_t, void* vrednost, void* kontekst)
{
    static_cast<Zbirovi*>(kontekst)->upiti += static_cast<const UpitNavise*>(vrednost)->trazeno;
    return HashMapAkcija::ZADRZI;
}

/// Tri nejednakosti iz dizajna. Ne zavisi od broja klijenata i odobrenja.
static bool VazeNejednakosti(const Obrada* o)
{
    return o->U <= o->H && o->H + o->R <= o->pod.budzet && o->U + o->W <= o->H + o->R;
}

bool Obrada_ProveriInvarijante(Obrada* o)
{
    Zbirovi z = {};
    HashMap_Obidji(&o->klijenti, SaberiKlijenta, &z);
    HashMap_Obidji(&o->odobrenja, SaberiOdobrenje, &z);
    HashMap_Obidji(&o->upiti, SaberiUpit, &z);
    uint64_t ceka = 0;
    for (ListaCvor* c = Lista_Prvi(&o->cekanje); c != nullptr; c = Lista_Sledeci(c)) {
        ceka += static_cast<const ZahtevKlijenta*>(Lista_Vrednost(c))->snaga;
    }

    return VazeNejednakosti(o) &&
           o->U == z.odobreno_uredjajima + z.odobreno_agregatorima + Karantin_Ukupno(&o->karantin) &&
           z.odobrenja == z.odobreno_uredjajima && o->R == z.upiti && o->W == ceka;
}

// ---------------------------------------------------------------------------------------------
// Javne funkcije
// ---------------------------------------------------------------------------------------------

bool Obrada_Inicijalizuj(Obrada* o, const ObradaPodesavanja* pod)
{
    *o = {};
    o->pod = *pod;
    o->roditelj.soket = INVALID_SOCKET;
    o->stanje_roditelja = StanjeRegistracije::NEPOVEZAN;
    Karantin_Inicijalizuj(&o->karantin, Konst::KARANTIN_MS);
    if (!HashMap_Inicijalizuj(&o->klijenti, sizeof(Klijent), 256) ||
        !HashMap_Inicijalizuj(&o->odobrenja, sizeof(SnagaW), 256) ||
        !HashMap_Inicijalizuj(&o->upiti, sizeof(UpitNavise), 64) ||
        !Lista_Inicijalizuj(&o->cekanje, sizeof(ZahtevKlijenta)) ||
        !Trag_Inicijalizuj(&o->trag, pod->trag_najvise)) {
        Obrada_Oslobodi(o);
        return false;
    }
    return true;
}

void Obrada_Oslobodi(Obrada* o)
{
    HashMap_Oslobodi(&o->klijenti);
    HashMap_Oslobodi(&o->odobrenja);
    HashMap_Oslobodi(&o->upiti);
    Lista_Oslobodi(&o->cekanje);
    Karantin_Oslobodi(&o->karantin);
    Trag_Oslobodi(&o->trag);
    *o = {};
}

/// Poruke koje sme da pošalje samo registrovano dete. Poruke neregistrovane veze i veze koja se
/// prekida ne menjaju budžet.
static void ObradiPorukuDeteta(Obrada* o, const Poruka* p, uint64_t sada_ms, Red* izlaz)
{
    Klijent* k = NadjiKlijenta(o, p->veza);
    if (k == nullptr) {
        ++o->brojaci.gresaka_protokola;
        return;
    }
    if (k->iskljucen) {
        return;
    }
    if (p->tip == TipPoruke::POWER_REQ) {
        ObradiPowerReq(o, k, p, sada_ms, izlaz);
    } else if (p->tip == TipPoruke::RELEASE) {
        ObradiRelease(o, k, p, sada_ms, izlaz);
    } else {
        ObradiStatus(o, k, p, sada_ms, izlaz);
    }
}

void Obrada_Obradi(Obrada* o, const Poruka* ulaz, uint64_t sada_ms, Red* izlaz)
{
    switch (ulaz->tip) {
    case TipPoruke::REGISTER:
        ObradiRegister(o, ulaz, sada_ms, izlaz);
        break;
    case TipPoruke::POWER_REQ:
    case TipPoruke::RELEASE:
    case TipPoruke::STATUS:
        ObradiPorukuDeteta(o, ulaz, sada_ms, izlaz);
        break;
    case TipPoruke::REGISTER_ACK:
        ObradiRegisterAck(o, ulaz);
        break;
    case TipPoruke::POWER_RESP:
        if (JeAktivanRoditelj(o, ulaz->veza)) {
            ObradiPowerResp(o, ulaz, sada_ms, izlaz);
        }
        break;
    case TipPoruke::PARENT_UP:
        ObradiParentUp(o, ulaz);
        break;
    case TipPoruke::TICK:
        ObradiTick(o, izlaz);
        break;
    default:
        break;  // prekidi, REVOKE i SHUTDOWN: A5
    }

#ifdef NDEBUG
    // Potpuna provera obilazi sva odobrenja. Posle svakog događaja bi kvarila merenje kašnjenja.
    const bool potpuna = ulaz->tip == TipPoruke::TICK;
#else
    const bool potpuna = true;
#endif
    if (!(potpuna ? Obrada_ProveriInvarijante(o) : VazeNejednakosti(o))) {
        ++o->brojaci.prekrsaja;
        assert(!"Invarijanta budzeta nije ispunjena");
    }
}
