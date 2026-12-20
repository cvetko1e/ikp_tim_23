/**
 * @file uredjaj.cpp
 * Nit T_uredjaj Potrošača (K10). Ugovor i tok su opisani u uredjaj.h.
 *
 * Svako čekanje (odgovor, zadržavanje snage, REGISTER_ACK, početak) ide kroz Cekaj: select()
 * na jednom soketu sa korakom od najviše 100 ms, pa uređaj čita sve poruke i dok čeka, a stop
 * event vidi za najviše 100 ms. Samo spor klijent namerno ne čita (vidi RadiSporo).
 */

#include "uredjaj.h"

#include "konstante.h"
#include "protokol.h"
#include "soketi.h"

#include <process.h>
#include <stdlib.h>
#include <string.h>

namespace {

constexpr uint32_t KORAK_MS        = 100;        ///< najduže jedno čekanje u select()
constexpr uint32_t TISINA_MS       = 1000;       ///< spor uređaj čita dok toliko ništa ne stigne
/// SO_RCVBUF sporog uređaja. Bez njega Windows sam povećava prijemni bafer, pa nepročitani
/// odgovori stanu u kernel i agregator sporog klijenta ne vidi (vidi uredjaj.h, spor klijent).
constexpr uint32_t SPOR_PRIJEM_B   = 4 * 1024;
constexpr uint32_t ZATVARANJE_MS   = 1000;       ///< najduže čekanje da agregator zatvori vezu
constexpr unsigned STEK_B          = 64 * 1024;  ///< stek niti; uređaja može biti hiljade
constexpr int      NEMA_ACK        = -1;

/// Ishod jednog čekanja.
enum class Kraj { USLOV, ISTEKLO, STOP, PREKID };

/// Uslov koji Cekaj proverava posle svake pročitane grupe poruka.
typedef bool (*Uslov)(const Uredjaj* u, const ZapisZahteva* z);

uint64_t Sada()
{
    return GetTickCount64();
}

uint64_t Qpc()
{
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return static_cast<uint64_t>(t.QuadPart);
}

/// Da li je glavna nit zatražila gašenje.
bool Zaustavljen(const Uredjaj* u)
{
    return WaitForSingleObject(u->pod->stop, 0) == WAIT_OBJECT_0;
}

/// xorshift32: dovoljno za raspodelu traženih snaga, ponovljiv za isti id i krug.
uint32_t Slucajno(Uredjaj* u)
{
    uint32_t x = u->slucajno;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    u->slucajno = x;
    return x;
}

/// Slučajna snaga u [snaga_min, snaga_max].
SnagaW SlucajnaSnaga(Uredjaj* u)
{
    const uint64_t opseg = static_cast<uint64_t>(u->pod->snaga_max) - u->pod->snaga_min + 1;
    return static_cast<SnagaW>(u->pod->snaga_min + Slucajno(u) % opseg);
}

/// Razlika QPC vrednosti u mikrosekundama, ograničena na uint32_t.
uint32_t Mikrosekunde(const Uredjaj* u, uint64_t od, uint64_t do_)
{
    if (do_ <= od || u->pod->qpc_frekvencija <= 0) {
        return 0;
    }
    const uint64_t razlika = do_ - od;
    const uint64_t f = static_cast<uint64_t>(u->pod->qpc_frekvencija);
    const uint64_t us = razlika / f * 1000000u + razlika % f * 1000000u / f;
    return us > 0xFFFFFFFFull ? 0xFFFFFFFFu : static_cast<uint32_t>(us);
}

/// Prevodi zapis iz CEKA u konačan ishod i održava brojač zapisa koji čekaju.
void Razresi(Uredjaj* u, ZapisZahteva* z, IshodZahteva ishod)
{
    if (z->ishod == IshodZahteva::CEKA && u->cekaju > 0) {
        --u->cekaju;
    }
    z->ishod = ishod;
    switch (ishod) {
    case IshodZahteva::ODOBREN:   ++u->stat.odobreno; break;
    case IshodZahteva::ODBIJEN:   ++u->stat.odbijeno; break;
    case IshodZahteva::IZGUBLJEN: ++u->stat.izgubljeno; break;
    case IshodZahteva::PREKINUT:  ++u->stat.prekinuto; break;
    default: break;
    }
}

/// Zahtev bez odgovora do isteka čekanja postaje IZGUBLJEN.
void OznaciIstekle(Uredjaj* u)
{
    if (u->cekaju == 0) {
        return;
    }
    const uint64_t sada = Sada();
    for (uint32_t i = 0; i < u->poslednji_req; ++i) {
        ZapisZahteva* z = &u->zapisi[i];
        if (z->ishod == IshodZahteva::CEKA && sada >= z->poslat_ms + u->pod->cekanje_ms) {
            Razresi(u, z, IshodZahteva::IZGUBLJEN);
        }
    }
}

/// Zatvara vezu. Zahtevi koji čekaju odgovor postaju PREKINUT, a odobrena snaga se od tog
/// trenutka više ne koristi (PODELA 5.4). `pukla` razlikuje prekid veze od zatvaranja koje je
/// uređaj sam izabrao (kraj, gašenje, neuspela registracija). Kada je veza pukla, zahtev kome
/// je čekanje već isteklo ostaje IZGUBLJEN; pri gašenju su svi koji čekaju PREKINUT.
void ZatvoriVezu(Uredjaj* u, bool pukla)
{
    if (u->soket == INVALID_SOCKET) {
        return;
    }
    Soket_Zatvori(&u->soket);
    KruzniBafer_Isprazni(&u->rx);
    if (pukla && u->registrovan && !u->kraj) {
        ++u->stat.prekida_veze;
    }
    u->registrovan = false;
    if (pukla) {
        OznaciIstekle(u);
    }
    if (u->cekaju == 0 && u->drzi == 0) {
        return;
    }
    const uint64_t sada = Sada();
    for (uint32_t i = 0; i < u->poslednji_req; ++i) {
        ZapisZahteva* z = &u->zapisi[i];
        if (z->ishod == IshodZahteva::CEKA) {
            Razresi(u, z, IshodZahteva::PREKINUT);
        } else if (z->ishod == IshodZahteva::ODOBREN && z->kraj_ms == 0) {
            z->kraj_ms = sada;
        }
    }
    u->cekaju = 0;
    u->drzi = 0;
}

/// Šalje celu poruku na neblokirajući soket. Kada je bafer soketa pun, čeka na writefds u
/// koracima od 100 ms, a najviše TX_SPOR_MS (5 s) ukupno. Posle FIN-a (`kraj`) ne šalje ništa
/// i vraća false. Ako je već počelo gašenje, ako veza pukne ili slanje ne napreduje, zatvara
/// vezu i vraća false. U `*predato` upisuje koliko je bajtova predato soketu.
bool Posalji(Uredjaj* u, const Poruka* p, int* predato = nullptr)
{
    int poslato = 0;
    if (predato != nullptr) {
        *predato = 0;
    }
    if (u->soket == INVALID_SOCKET || u->kraj) {
        return false;
    }
    if (Zaustavljen(u)) {
        ZatvoriVezu(u, false);  // posle stop-a uređaj ne šalje ni zahteve ni RELEASE
        return false;
    }
    uint8_t buf[MAX_PORUKA_B];
    const int n = Protokol_Serijalizuj(p, buf, static_cast<int>(sizeof(buf)));
    if (n <= 0) {
        ZatvoriVezu(u, false);
        return false;
    }
    const uint64_t rok = Sada() + Konst::TX_SPOR_MS;
    while (poslato < n) {
        const int r = send(u->soket, reinterpret_cast<const char*>(buf) + poslato, n - poslato, 0);
        if (r > 0) {
            poslato += r;
            if (predato != nullptr) {
                *predato = poslato;
            }
            continue;
        }
        if (r == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK && !Zaustavljen(u) &&
            Sada() < rok) {
            fd_set pisanje;
            FD_ZERO(&pisanje);
            FD_SET(u->soket, &pisanje);
            timeval tv = {0, static_cast<long>(KORAK_MS * 1000)};
            if (select(0, nullptr, &pisanje, nullptr, &tv) != SOCKET_ERROR) {
                continue;
            }
        }
        ZatvoriVezu(u, !Zaustavljen(u));
        return false;
    }
    return true;
}

/// Vraća snagu zahteva porukom RELEASE i beleži kraj korišćenja. Za snagu koju uređaj koristi
/// smanjuje `drzi`; za zakasnelo odobrenje samo vraća iznos koji je agregator upisao.
void VratiSnagu(Uredjaj* u, ZapisZahteva* z)
{
    if (z->ishod == IshodZahteva::ODOBREN && z->kraj_ms == 0 && u->drzi > 0) {
        --u->drzi;
    }
    z->kraj_ms = Sada();
    Poruka p = Poruka_Napravi(TipPoruke::RELEASE);
    p.telo.rel.req_id = z->req_id;
    p.telo.rel.snaga = z->snaga;
    if (Posalji(u, &p)) {
        ++u->stat.release;
    }
}

/// POWER_RESP: upisuje odgovor u zapis zahteva ili ga broji kao zakasneo, duplikat ili nepoznat.
void ObradiOdgovor(Uredjaj* u, const TeloPowerResp* r)
{
    const uint64_t qpc = Qpc();
    const uint64_t sada = Sada();
    // Odgovor važi samo na potvrđenoj vezi i za req_id poslat na njoj. Odgovori na zahteve stare
    // veze ne mogu da stignu na novu, pa se broje kao nepoznati i ne menjaju zapise.
    if (!u->registrovan || r->req_id < u->prvi_req || r->req_id > u->poslednji_req ||
        r->req_id == 0) {
        ++u->stat.nepoznatih;
        return;
    }
    ZapisZahteva* z = &u->zapisi[r->req_id - 1];
    // Odgovor posle isteka čekanja je zakasneo i kada stigne pre nego što ga Cekaj označi.
    if (z->ishod == IshodZahteva::CEKA && sada > z->poslat_ms + u->pod->cekanje_ms) {
        Razresi(u, z, IshodZahteva::IZGUBLJEN);
    }
    const bool odobreno = r->odobreno != 0;
    if (odobreno && r->snaga != z->snaga) {
        ++u->stat.neocekivanih;  // agregator odobrava ceo traženi iznos
    }
    switch (z->ishod) {
    case IshodZahteva::CEKA:
        z->odgovor_ms = sada;
        z->kasnjenje_us = Mikrosekunde(u, z->qpc_slanja, qpc);
        if (odobreno) {
            z->razlog = Razlog::OK;
            Razresi(u, z, IshodZahteva::ODOBREN);
            ++u->drzi;
        } else {
            z->razlog = r->razlog;
            Razresi(u, z, IshodZahteva::ODBIJEN);
            const uint8_t indeks = static_cast<uint8_t>(r->razlog);
            if (indeks < 6) {
                ++u->stat.odbijeno_po_razlogu[indeks];
            }
        }
        break;
    case IshodZahteva::IZGUBLJEN:
        if (z->zakasneo) {
            ++u->stat.duplikata;
            break;
        }
        z->zakasneo = true;
        z->odgovor_ms = sada;
        z->razlog = odobreno ? Razlog::OK : r->razlog;
        ++u->stat.zakasnelo;
        if (odobreno) {
            VratiSnagu(u, z);  // agregator je upisao dodelu, a uređaj je od zahteva odustao
        }
        break;
    case IshodZahteva::ODOBREN:
    case IshodZahteva::ODBIJEN:
        ++u->stat.duplikata;
        break;
    default:
        // PREKINUT: odgovor sa stare veze ne može da stigne na novu.
        ++u->stat.nepoznatih;
        break;
    }
}

/// REVOKE: uređaj odmah prestaje da koristi svu odobrenu snagu i za nju ne šalje RELEASE.
void ObradiOpoziv(Uredjaj* u)
{
    ++u->stat.revoke;
    if (u->drzi == 0) {
        return;
    }
    const uint64_t sada = Sada();
    for (uint32_t i = 0; i < u->poslednji_req; ++i) {
        ZapisZahteva* z = &u->zapisi[i];
        if (z->ishod == IshodZahteva::ODOBREN && z->kraj_ms == 0) {
            z->opozvan = true;
            z->kraj_ms = sada;
            ++u->stat.opozvano;
        }
    }
    u->drzi = 0;
}

/// Obrađuje jednu poruku sa agregatora.
void ObradiPoruku(Uredjaj* u, const Poruka* p)
{
    switch (p->tip) {
    case TipPoruke::POWER_RESP:
        ObradiOdgovor(u, &p->telo.resp);
        break;
    case TipPoruke::REVOKE:
        ObradiOpoziv(u);
        break;
    case TipPoruke::REGISTER_ACK:
        if (!u->registrovan && u->ack == NEMA_ACK) {
            u->ack = static_cast<int>(p->telo.ack.status);
        } else {
            ++u->stat.neocekivanih;
        }
        break;
    default:
        ++u->stat.neocekivanih;  // REGISTER, POWER_REQ, RELEASE i STATUS idu samo naviše
        break;
    }
}

/// Jedan recv i obrada svih celih poruka. Pri kraju veze ili grešci formata zatvara vezu.
void Procitaj(Uredjaj* u)
{
    uint32_t mesto = 0;
    uint8_t* deo = KruzniBafer_SlobodanDeo(&u->rx, &mesto);
    if (deo == nullptr || mesto == 0) {
        ++u->stat.gresaka_protokola;  // ne može: posle obrade u baferu ostaje manje od jedne poruke
        ZatvoriVezu(u, true);
        return;
    }
    const int r = recv(u->soket, reinterpret_cast<char*>(deo), static_cast<int>(mesto), 0);
    if (r == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK) {
        return;
    }
    if (r <= 0) {
        ZatvoriVezu(u, true);
        return;
    }
    KruzniBafer_PotvrdiUpis(&u->rx, static_cast<uint32_t>(r));
    for (;;) {
        Poruka p;
        const int k = Protokol_Izvuci(&u->rx, &p);
        if (k == 0) {
            return;
        }
        if (k < 0) {
            ++u->stat.gresaka_protokola;
            ZatvoriVezu(u, true);
            return;
        }
        ObradiPoruku(u, &p);
        if (u->soket == INVALID_SOCKET) {
            return;  // slanje RELEASE za zakasnelo odobrenje nije uspelo
        }
    }
}

/// Čeka na podatke najviše `ms` (≤ KORAK_MS) i čita ih. Vraća true ako je nešto stiglo.
bool CitajJednom(Uredjaj* u, uint64_t ms)
{
    fd_set citanje;
    FD_ZERO(&citanje);
    FD_SET(u->soket, &citanje);
    timeval tv = {0, static_cast<long>(ms * 1000)};
    const int s = select(0, &citanje, nullptr, nullptr, &tv);
    if (s == SOCKET_ERROR) {
        ZatvoriVezu(u, true);
        return false;
    }
    if (s == 0) {
        return false;
    }
    Procitaj(u);
    return true;
}

/// Čita poruke dok `uslov` ne postane tačan, dok ne dođe trenutak `do_ms`, dok ne počne
/// gašenje ili dok veza ne pukne. Uslov nullptr znači samo čitanje do `do_ms`.
Kraj Cekaj(Uredjaj* u, uint64_t do_ms, Uslov uslov, const ZapisZahteva* z)
{
    for (;;) {
        if (u->soket == INVALID_SOCKET) {
            return Kraj::PREKID;
        }
        if (uslov != nullptr && uslov(u, z)) {
            return Kraj::USLOV;
        }
        if (Zaustavljen(u)) {
            return Kraj::STOP;
        }
        const uint64_t sada = Sada();
        if (sada >= do_ms) {
            return Kraj::ISTEKLO;
        }
        const uint64_t ostalo = do_ms - sada;
        CitajJednom(u, ostalo < KORAK_MS ? ostalo : KORAK_MS);
    }
}

bool Odgovoren(const Uredjaj*, const ZapisZahteva* z)
{
    return z->ishod != IshodZahteva::CEKA;
}

bool NeDrzi(const Uredjaj* u, const ZapisZahteva*)
{
    return u->drzi == 0;
}

bool AckStigao(const Uredjaj* u, const ZapisZahteva*)
{
    return u->ack != NEMA_ACK;
}

bool NistaNeCeka(const Uredjaj* u, const ZapisZahteva*)
{
    return u->cekaju == 0;
}

/// Povezuje se i registruje (PODELA 5.1). Vraća true kada je veza aktivna, a false pri gašenju
/// ili kada posle najvise_pokusaja uzastopnih neuspeha odustane.
bool PoveziIRegistruj(Uredjaj* u)
{
    const UredjajPodesavanja* pod = u->pod;
    for (uint32_t neuspeha = 0;;) {
        if (Zaustavljen(u)) {
            return false;
        }
        uint32_t pauza = pod->pauza_povezivanja_ms;
        u->soket = Soket_Povezi(&u->adresa, pod->povezivanje_ms,
                                pod->spor ? SPOR_PRIJEM_B : 0);
        if (u->soket != INVALID_SOCKET) {
            KruzniBafer_Isprazni(&u->rx);
            u->ack = NEMA_ACK;
            u->kraj = false;
            u->prvi_req = u->poslednji_req + 1;
            Poruka reg = Poruka_Napravi(TipPoruke::REGISTER);
            reg.telo.reg.tip_klijenta = Uloga::UREDJAJ;
            reg.telo.reg.id = u->id;
            reg.telo.reg.budzet = 0;
            Kraj k = Kraj::PREKID;
            if (Posalji(u, &reg)) {
                k = Cekaj(u, Sada() + pod->ack_ms, AckStigao, nullptr);
            }
            if (k == Kraj::USLOV &&
                u->ack == static_cast<int>(StatusRegistracije::PRIHVACEN)) {
                u->registrovan = true;
                ++u->stat.registracija;
                return true;
            }
            if (k == Kraj::USLOV) {
                ++u->stat.odbijenih_registracija;  // DUPLI_ID: ponovo tek posle 2 s
                pauza = pod->pauza_posle_odbijanja_ms;
            } else if (k != Kraj::STOP && !Zaustavljen(u)) {
                ++u->stat.neuspelih_povezivanja;
            }
            ZatvoriVezu(u, false);
            if (Zaustavljen(u)) {
                return false;
            }
        } else {
            ++u->stat.neuspelih_povezivanja;
        }
        if (++neuspeha >= pod->najvise_pokusaja) {
            return false;
        }
        if (WaitForSingleObject(pod->stop, pauza) == WAIT_OBJECT_0) {
            return false;
        }
    }
}

/// Šalje POWER_REQ sa sledećim req_id. Vraća zapis u stanju CEKA, ili nullptr ako slanje nije
/// uspelo (veza je tada zatvorena). Zahtev od kog soketu nije predat nijedan bajt ostaje
/// neposlat i req_id se ne troši; delimično predat zahtev je poslat i PREKINUT.
ZapisZahteva* PosaljiZahtev(Uredjaj* u)
{
    if (u->soket == INVALID_SOCKET || !u->registrovan) {
        return nullptr;
    }
    const uint32_t req_id = u->poslednji_req + 1;
    ZapisZahteva* z = &u->zapisi[req_id - 1];
    const SnagaW snaga = SlucajnaSnaga(u);

    Poruka p = Poruka_Napravi(TipPoruke::POWER_REQ);
    p.telo.req.req_id = req_id;
    p.telo.req.snaga = snaga;
    p.telo.req.rok_ms = u->pod->rok_ms;
    const uint64_t qpc = Qpc();
    const uint64_t poslat = Sada();
    int predato = 0;
    const bool ok = Posalji(u, &p, &predato);
    if (predato == 0) {
        return nullptr;  // ništa nije otišlo: zapis ostaje NEPOSLAT
    }
    u->poslednji_req = req_id;
    z->req_id = req_id;
    z->snaga = snaga;
    z->razlog = Razlog::OK;
    z->qpc_slanja = qpc;
    z->poslat_ms = poslat;
    ++u->stat.poslato;
    if (!ok) {
        Razresi(u, z, IshodZahteva::PREKINUT);  // deo poruke je otišao, a veza je zatvorena
        return nullptr;
    }
    z->ishod = IshodZahteva::CEKA;
    ++u->cekaju;
    return z;
}

/// Čeka zajednički početak i za to vreme čita poruke.
void CekajPocetak(Uredjaj* u)
{
    HANDLE dogadjaji[2] = {u->pod->start, u->pod->stop};
    for (;;) {
        if (u->soket == INVALID_SOCKET) {
            WaitForMultipleObjects(2, dogadjaji, FALSE, INFINITE);
            return;
        }
        if (WaitForMultipleObjects(2, dogadjaji, FALSE, 0) != WAIT_TIMEOUT) {
            return;
        }
        Cekaj(u, Sada() + KORAK_MS, nullptr, nullptr);
    }
}

/// Uobičajen uređaj: jedan zahtev za drugim, odgovor, zadržavanje, RELEASE.
void RadiNormalno(Uredjaj* u)
{
    const UredjajPodesavanja* pod = u->pod;
    while (u->poslednji_req < pod->zahteva && !Zaustavljen(u)) {
        if (u->soket == INVALID_SOCKET) {
            if (!PoveziIRegistruj(u)) {
                return;
            }
            continue;  // stop je mogao da stigne tokom registracije
        }
        ZapisZahteva* z = PosaljiZahtev(u);
        if (z == nullptr) {
            continue;  // veza je pukla pri slanju; sledeći prolaz se ponovo povezuje
        }
        const Kraj k = Cekaj(u, z->poslat_ms + pod->cekanje_ms, Odgovoren, z);
        if (k == Kraj::ISTEKLO) {
            Razresi(u, z, IshodZahteva::IZGUBLJEN);
            continue;
        }
        if (k != Kraj::USLOV || z->ishod != IshodZahteva::ODOBREN) {
            continue;
        }
        // Drži snagu i čita poruke, da bi REVOKE video odmah (PODELA 5.4, pretpostavka 2).
        if (Cekaj(u, Sada() + pod->zadrzavanje_ms, NeDrzi, nullptr) == Kraj::ISTEKLO) {
            VratiSnagu(u, z);
        }
    }
}

/// Čita sve što stiže dok `ms` ništa ne stigne, dok veza ne pukne ili ne počne gašenje.
void CitajDoTisine(Uredjaj* u, uint32_t ms)
{
    uint64_t poslednje = Sada();
    while (u->soket != INVALID_SOCKET && !Zaustavljen(u)) {
        if (CitajJednom(u, KORAK_MS)) {
            poslednje = Sada();
        } else if (Sada() - poslednje >= ms) {
            return;
        }
    }
}

/// Spor klijent (uredjaj.h): prvi zahtev normalno, ostali bez čitanja, pa `spor_ms` bez
/// čitanja, a zatim pročita sve što je stiglo.
void RadiSporo(Uredjaj* u)
{
    const UredjajPodesavanja* pod = u->pod;
    // Veza je mogla da pukne dok je uređaj čekao zajednički početak.
    if (u->soket == INVALID_SOCKET && (!PoveziIRegistruj(u) || Zaustavljen(u))) {
        return;
    }
    ZapisZahteva* prvi = PosaljiZahtev(u);
    if (prvi != nullptr &&
        Cekaj(u, prvi->poslat_ms + pod->cekanje_ms, Odgovoren, prvi) == Kraj::ISTEKLO) {
        Razresi(u, prvi, IshodZahteva::IZGUBLJEN);
    }
    while (u->poslednji_req < pod->zahteva && u->soket != INVALID_SOCKET && !Zaustavljen(u)) {
        if (PosaljiZahtev(u) == nullptr) {
            break;
        }
    }
    if (u->soket == INVALID_SOCKET ||
        WaitForSingleObject(pod->stop, pod->spor_ms) == WAIT_OBJECT_0) {
        return;
    }
    CitajDoTisine(u, TISINA_MS);
    if (u->cekaju > 0 && u->soket != INVALID_SOCKET) {
        const ZapisZahteva* poslednji = &u->zapisi[u->poslednji_req - 1];
        Cekaj(u, poslednji->poslat_ms + pod->cekanje_ms, NistaNeCeka, nullptr);
    }
    OznaciIstekle(u);
}

/// Da li svaki izgubljen zahtev sa trenutne veze ima (zakasneli) odgovor.
bool SviZakasneliStigli(const Uredjaj* u, const ZapisZahteva*)
{
    for (uint32_t req_id = u->prvi_req; req_id <= u->poslednji_req && req_id > 0; ++req_id) {
        const ZapisZahteva* z = &u->zapisi[req_id - 1];
        if (z->ishod == IshodZahteva::IZGUBLJEN && !z->zakasneo) {
            return false;
        }
    }
    return true;
}

/// Uredan kraj veze posle testa. Najviše 1 s čeka zakasnele odgovore na izgubljene zahteve
/// (smer slanja je još otvoren, pa zakasnelo odobrenje može da vrati), vraća snagu koju još
/// drži, šalje FIN i čita dok agregator ne zatvori vezu (najviše 1 s). Zato se soket zatvara
/// bez nepročitanih podataka, pa Windows šalje FIN, a ne RST, i RELEASE sigurno stiže.
void ZavrsiUredno(Uredjaj* u)
{
    if (u->soket != INVALID_SOCKET && !SviZakasneliStigli(u, nullptr)) {
        Cekaj(u, Sada() + ZATVARANJE_MS, SviZakasneliStigli, nullptr);
    }
    for (uint32_t i = 0; i < u->poslednji_req && u->drzi > 0 && u->soket != INVALID_SOCKET; ++i) {
        ZapisZahteva* z = &u->zapisi[i];
        if (z->ishod == IshodZahteva::ODOBREN && z->kraj_ms == 0) {
            VratiSnagu(u, z);
        }
    }
    if (u->soket == INVALID_SOCKET || Zaustavljen(u)) {
        return;
    }
    u->kraj = true;  // kraj veze koji je uređaj tražio nije prekid; posle FIN-a nema slanja
    shutdown(u->soket, SD_SEND);
    const uint64_t rok = Sada() + ZATVARANJE_MS;
    while (u->soket != INVALID_SOCKET && !Zaustavljen(u) && Sada() < rok) {
        CitajJednom(u, KORAK_MS);
    }
}

/// Telo niti T_uredjaj.
unsigned __stdcall Uredjaj_Petlja(void* arg)
{
    Uredjaj* u = static_cast<Uredjaj*>(arg);
    const UredjajPodesavanja* pod = u->pod;

    const bool registrovan = PoveziIRegistruj(u);
    if (registrovan) {
        InterlockedIncrement(pod->registrovanih);
    }
    InterlockedIncrement(pod->spremnih);
    if (registrovan) {
        CekajPocetak(u);
        if (!Zaustavljen(u)) {
            if (pod->spor) {
                RadiSporo(u);
            } else {
                RadiNormalno(u);
            }
        }
        // Na gašenje zahtev koji čeka ostaje PREKINUT i kada mu je čekanje upravo isteklo.
        if (!Zaustavljen(u)) {
            OznaciIstekle(u);
            ZavrsiUredno(u);
        }
    }
    ZatvoriVezu(u, false);
    u->stat.neposlato = pod->zahteva - u->poslednji_req;
    return 0;
}

}  // namespace

const char* Ishod_Ime(IshodZahteva ishod)
{
    switch (ishod) {
    case IshodZahteva::NEPOSLAT:  return "NEPOSLAT";
    case IshodZahteva::CEKA:      return "CEKA";
    case IshodZahteva::ODOBREN:   return "ODOBREN";
    case IshodZahteva::ODBIJEN:   return "ODBIJEN";
    case IshodZahteva::IZGUBLJEN: return "IZGUBLJEN";
    case IshodZahteva::PREKINUT:  return "PREKINUT";
    }
    return "?";
}

UredjajPodesavanja Uredjaj_Podrazumevano()
{
    UredjajPodesavanja pod;
    memset(&pod, 0, sizeof(pod));
    pod.zahteva = 1;
    pod.snaga_min = 1000;
    pod.snaga_max = 10000;
    pod.zadrzavanje_ms = 100;
    pod.rok_ms = Konst::ROK_UREDJAJA_MS;
    pod.cekanje_ms = Konst::CEKANJE_UREDJAJA_MS;
    pod.spor_ms = 10000;
    pod.povezivanje_ms = 1000;
    pod.ack_ms = 2000;
    pod.pauza_povezivanja_ms = Konst::POVEZIVANJE_PAUZA_MS;
    pod.pauza_posle_odbijanja_ms = Konst::KARANTIN_MS;
    pod.najvise_pokusaja = 10;
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    pod.qpc_frekvencija = f.QuadPart;
    return pod;
}

bool Uredjaj_Inicijalizuj(Uredjaj* u, const UredjajPodesavanja* pod, const AdresaIpPort* adresa,
                          uint32_t id)
{
    if (u == nullptr) {
        return false;
    }
    memset(u, 0, sizeof(*u));
    u->soket = INVALID_SOCKET;
    u->ack = NEMA_ACK;
    if (pod == nullptr || adresa == nullptr || pod->zahteva == 0 || pod->snaga_min == 0 ||
        pod->snaga_min > pod->snaga_max || pod->najvise_pokusaja == 0 ||
        pod->start == nullptr || pod->stop == nullptr || pod->spremnih == nullptr ||
        pod->registrovanih == nullptr) {
        return false;
    }
    u->zapisi = static_cast<ZapisZahteva*>(calloc(pod->zahteva, sizeof(ZapisZahteva)));
    if (u->zapisi == nullptr || !KruzniBafer_Inicijalizuj(&u->rx, Konst::RX_BAFER_B)) {
        Uredjaj_Oslobodi(u);
        return false;
    }
    u->pod = pod;
    u->adresa = *adresa;
    u->id = id;
    // Dok nit ne pošalje ništa, svi zahtevi su neposlati; tako je i uređaj čija nit nije
    // pokrenuta dosledan u izveštaju. Nit na kraju upisuje stvaran broj.
    u->stat.neposlato = pod->zahteva;
    // Seme zavisi od id-ja i kruga, pa se tražene snage ponavljaju pri istom pokretanju.
    u->slucajno = (id * 2654435761u) ^ (pod->krug * 0x9E3779B9u) ^ 0xA5A5A5A5u;
    if (u->slucajno == 0) {
        u->slucajno = 1;
    }
    return true;
}

bool Uredjaj_Pokreni(Uredjaj* u)
{
    if (u == nullptr || u->zapisi == nullptr || u->nit != nullptr) {
        return false;
    }
    const uintptr_t h = _beginthreadex(nullptr, STEK_B, Uredjaj_Petlja, u,
                                       STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (h == 0) {
        return false;
    }
    u->nit = reinterpret_cast<HANDLE>(h);
    return true;
}

void Uredjaj_Sacekaj(Uredjaj* u)
{
    if (u == nullptr || u->nit == nullptr) {
        return;
    }
    WaitForSingleObject(u->nit, INFINITE);
    CloseHandle(u->nit);
    u->nit = nullptr;
}

void Uredjaj_Oslobodi(Uredjaj* u)
{
    if (u == nullptr) {
        return;
    }
    Soket_Zatvori(&u->soket);
    KruzniBafer_Oslobodi(&u->rx);
    free(u->zapisi);
    u->zapisi = nullptr;
}
