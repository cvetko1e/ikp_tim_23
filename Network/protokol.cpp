#include "protokol.h"

#include <string.h>

namespace {

/// Upisuje 16-bitni broj u network byte order (big-endian).
void Upisi16(uint8_t* b, uint16_t v)
{
    b[0] = static_cast<uint8_t>(v >> 8);
    b[1] = static_cast<uint8_t>(v);
}

/// Upisuje 32-bitni broj u network byte order (big-endian).
void Upisi32(uint8_t* b, uint32_t v)
{
    b[0] = static_cast<uint8_t>(v >> 24);
    b[1] = static_cast<uint8_t>(v >> 16);
    b[2] = static_cast<uint8_t>(v >> 8);
    b[3] = static_cast<uint8_t>(v);
}

/// Čita 16-bitni broj zapisan u network byte order.
uint16_t Citaj16(const uint8_t* b)
{
    return static_cast<uint16_t>((static_cast<uint32_t>(b[0]) << 8) | b[1]);
}

/// Čita 32-bitni broj zapisan u network byte order.
uint32_t Citaj32(const uint8_t* b)
{
    return (static_cast<uint32_t>(b[0]) << 24) | (static_cast<uint32_t>(b[1]) << 16) |
           (static_cast<uint32_t>(b[2]) << 8) | static_cast<uint32_t>(b[3]);
}

bool DozvoljenaUloga(uint8_t v)
{
    return v == static_cast<uint8_t>(Uloga::UREDJAJ) || v == static_cast<uint8_t>(Uloga::AGREGATOR);
}

bool DozvoljenStatusRegistracije(uint8_t v)
{
    return v <= static_cast<uint8_t>(StatusRegistracije::DUPLI_ID);
}

bool DozvoljenRazlog(uint8_t v)
{
    return v <= static_cast<uint8_t>(Razlog::GASENJE);
}

/// Upisuje telo poruke od adrese `t`. Vraća false za nedozvoljenu vrednost enum polja.
bool UpisiTelo(const Poruka* p, uint8_t* t)
{
    switch (p->tip) {
    case TipPoruke::REGISTER: {
        const uint8_t uloga = static_cast<uint8_t>(p->telo.reg.tip_klijenta);
        if (!DozvoljenaUloga(uloga)) return false;
        t[0] = uloga;
        Upisi32(t + 1, p->telo.reg.id);
        Upisi32(t + 5, p->telo.reg.budzet);
        return true;
    }
    case TipPoruke::REGISTER_ACK: {
        const uint8_t status = static_cast<uint8_t>(p->telo.ack.status);
        if (!DozvoljenStatusRegistracije(status)) return false;
        t[0] = status;
        Upisi32(t + 1, p->telo.ack.parent_id);
        return true;
    }
    case TipPoruke::POWER_REQ:
        Upisi32(t, p->telo.req.req_id);
        Upisi32(t + 4, p->telo.req.snaga);
        Upisi32(t + 8, p->telo.req.rok_ms);
        return true;
    case TipPoruke::POWER_RESP: {
        const uint8_t razlog = static_cast<uint8_t>(p->telo.resp.razlog);
        if (p->telo.resp.odobreno > 1 || !DozvoljenRazlog(razlog)) return false;
        Upisi32(t, p->telo.resp.req_id);
        t[4] = p->telo.resp.odobreno;
        t[5] = razlog;
        Upisi32(t + 6, p->telo.resp.snaga);
        return true;
    }
    case TipPoruke::RELEASE:
        Upisi32(t, p->telo.rel.req_id);
        Upisi32(t + 4, p->telo.rel.snaga);
        return true;
    case TipPoruke::STATUS:
        Upisi32(t, p->telo.status.id);
        Upisi32(t + 4, p->telo.status.parent_id);
        Upisi32(t + 8, p->telo.status.B);
        Upisi32(t + 12, p->telo.status.H);
        Upisi32(t + 16, p->telo.status.U);
        Upisi32(t + 20, p->telo.status.R);
        Upisi32(t + 24, p->telo.status.W);
        Upisi16(t + 28, p->telo.status.br_uredjaja);
        Upisi16(t + 30, p->telo.status.br_dece);
        return true;
    case TipPoruke::REVOKE: {
        const uint8_t razlog = static_cast<uint8_t>(p->telo.revoke.razlog);
        if (!DozvoljenRazlog(razlog)) return false;
        t[0] = razlog;
        return true;
    }
    default:
        return false;
    }
}

/// Čita telo poruke tipa p->tip sa adrese `t`. Vraća false za nedozvoljenu vrednost enum polja.
bool ProcitajTelo(Poruka* p, const uint8_t* t)
{
    switch (p->tip) {
    case TipPoruke::REGISTER:
        if (!DozvoljenaUloga(t[0])) return false;
        p->telo.reg.tip_klijenta = static_cast<Uloga>(t[0]);
        p->telo.reg.id = Citaj32(t + 1);
        p->telo.reg.budzet = Citaj32(t + 5);
        return true;
    case TipPoruke::REGISTER_ACK:
        if (!DozvoljenStatusRegistracije(t[0])) return false;
        p->telo.ack.status = static_cast<StatusRegistracije>(t[0]);
        p->telo.ack.parent_id = Citaj32(t + 1);
        return true;
    case TipPoruke::POWER_REQ:
        p->telo.req.req_id = Citaj32(t);
        p->telo.req.snaga = Citaj32(t + 4);
        p->telo.req.rok_ms = Citaj32(t + 8);
        return true;
    case TipPoruke::POWER_RESP:
        if (t[4] > 1 || !DozvoljenRazlog(t[5])) return false;
        p->telo.resp.req_id = Citaj32(t);
        p->telo.resp.odobreno = t[4];
        p->telo.resp.razlog = static_cast<Razlog>(t[5]);
        p->telo.resp.snaga = Citaj32(t + 6);
        return true;
    case TipPoruke::RELEASE:
        p->telo.rel.req_id = Citaj32(t);
        p->telo.rel.snaga = Citaj32(t + 4);
        return true;
    case TipPoruke::STATUS:
        p->telo.status.id = Citaj32(t);
        p->telo.status.parent_id = Citaj32(t + 4);
        p->telo.status.B = Citaj32(t + 8);
        p->telo.status.H = Citaj32(t + 12);
        p->telo.status.U = Citaj32(t + 16);
        p->telo.status.R = Citaj32(t + 20);
        p->telo.status.W = Citaj32(t + 24);
        p->telo.status.br_uredjaja = Citaj16(t + 28);
        p->telo.status.br_dece = Citaj16(t + 30);
        return true;
    case TipPoruke::REVOKE:
        if (!DozvoljenRazlog(t[0])) return false;
        p->telo.revoke.razlog = static_cast<Razlog>(t[0]);
        return true;
    default:
        return false;
    }
}

}  // namespace

int Protokol_DuzinaTela(TipPoruke tip)
{
    switch (tip) {
    case TipPoruke::REGISTER:     return TELO_REGISTER_B;
    case TipPoruke::REGISTER_ACK: return TELO_REGISTER_ACK_B;
    case TipPoruke::POWER_REQ:    return TELO_POWER_REQ_B;
    case TipPoruke::POWER_RESP:   return TELO_POWER_RESP_B;
    case TipPoruke::RELEASE:      return TELO_RELEASE_B;
    case TipPoruke::STATUS:       return TELO_STATUS_B;
    case TipPoruke::REVOKE:       return TELO_REVOKE_B;
    default:                      return -1;
    }
}

int Protokol_Serijalizuj(const Poruka* p, uint8_t* buf, int kapacitet)
{
    if (p == nullptr || buf == nullptr) {
        return -1;
    }
    const int duzina_tela = Protokol_DuzinaTela(p->tip);
    if (duzina_tela < 0) {
        return -1;  // interne i nepoznate poruke ne idu preko mreže
    }
    const int ukupno = ZAGLAVLJE_B + duzina_tela;
    if (kapacitet < ukupno) {
        return -1;
    }
    Upisi16(buf, static_cast<uint16_t>(p->tip));
    Upisi16(buf + 2, static_cast<uint16_t>(duzina_tela));
    if (!UpisiTelo(p, buf + ZAGLAVLJE_B)) {
        return -1;
    }
    return ukupno;
}

int Protokol_Izvuci(KruzniBafer* rx, Poruka* p)
{
    if (rx == nullptr || p == nullptr) {
        return -1;
    }
    if (KruzniBafer_Popunjeno(rx) < static_cast<uint32_t>(ZAGLAVLJE_B)) {
        return 0;
    }

    uint8_t zaglavlje[ZAGLAVLJE_B];
    KruzniBafer_Zaviri(rx, 0, zaglavlje, ZAGLAVLJE_B);
    const TipPoruke tip = static_cast<TipPoruke>(Citaj16(zaglavlje));
    const uint16_t duzina = Citaj16(zaglavlje + 2);

    const int ocekivana = Protokol_DuzinaTela(tip);
    if (ocekivana < 0 || duzina != ocekivana) {
        return -1;  // nepoznat ili interni tip, ili pogrešna dužina za tip
    }
    const uint32_t ukupno = static_cast<uint32_t>(ZAGLAVLJE_B) + duzina;
    if (KruzniBafer_Popunjeno(rx) < ukupno) {
        return 0;
    }

    uint8_t telo[TELO_STATUS_B];
    KruzniBafer_Zaviri(rx, ZAGLAVLJE_B, telo, duzina);
    Poruka rezultat = Poruka_Napravi(tip);
    if (!ProcitajTelo(&rezultat, telo)) {
        return -1;
    }
    KruzniBafer_Preskoci(rx, ukupno);
    *p = rezultat;
    return 1;
}
