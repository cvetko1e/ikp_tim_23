#include "tipovi.h"

#include <string.h>

Poruka Poruka_Napravi(TipPoruke tip)
{
    Poruka p;
    memset(&p, 0, sizeof(p));
    p.tip = tip;
    p.veza.soket = INVALID_SOCKET;

    // Aktivira član unije koji odgovara tipu, da čitanje tela odmah posle pravljenja
    // poruke ne bi čitalo neaktivan član (nedefinisano ponašanje u C++17).
    switch (tip) {
    case TipPoruke::REGISTER:     p.telo.reg = TeloRegister{};       break;
    case TipPoruke::REGISTER_ACK: p.telo.ack = TeloRegisterAck{};    break;
    case TipPoruke::POWER_REQ:    p.telo.req = TeloPowerReq{};       break;
    case TipPoruke::POWER_RESP:   p.telo.resp = TeloPowerResp{};     break;
    case TipPoruke::RELEASE:      p.telo.rel = TeloRelease{};        break;
    case TipPoruke::STATUS:       p.telo.status = TeloStatus{};      break;
    case TipPoruke::REVOKE:       p.telo.revoke = TeloRevoke{};      break;
    default:                                                         break;
    }
    return p;
}

bool Poruka_JeMrezna(TipPoruke tip)
{
    const uint16_t t = static_cast<uint16_t>(tip);
    return t >= static_cast<uint16_t>(TipPoruke::REGISTER) && t <= static_cast<uint16_t>(TipPoruke::REVOKE);
}

const char* Poruka_ImeTipa(TipPoruke tip)
{
    switch (tip) {
    case TipPoruke::NEPOZNATA:    return "NEPOZNATA";
    case TipPoruke::REGISTER:     return "REGISTER";
    case TipPoruke::REGISTER_ACK: return "REGISTER_ACK";
    case TipPoruke::POWER_REQ:    return "POWER_REQ";
    case TipPoruke::POWER_RESP:   return "POWER_RESP";
    case TipPoruke::RELEASE:      return "RELEASE";
    case TipPoruke::STATUS:       return "STATUS";
    case TipPoruke::REVOKE:       return "REVOKE";
    case TipPoruke::TICK:         return "TICK";
    case TipPoruke::DISCONNECT:   return "DISCONNECT";
    case TipPoruke::PARENT_DOWN:  return "PARENT_DOWN";
    case TipPoruke::PARENT_UP:    return "PARENT_UP";
    case TipPoruke::SHUTDOWN:     return "SHUTDOWN";
    case TipPoruke::ZATVORI:      return "ZATVORI";
    case TipPoruke::PREKINI:      return "PREKINI";
    }
    return "?";
}

const char* Razlog_Ime(Razlog razlog)
{
    switch (razlog) {
    case Razlog::OK:            return "OK";
    case Razlog::BUDZET:        return "BUDZET";
    case Razlog::ODOZGO:        return "ODOZGO";
    case Razlog::ROK:           return "ROK";
    case Razlog::BEZ_RODITELJA: return "BEZ_RODITELJA";
    case Razlog::GASENJE:       return "GASENJE";
    }
    return "?";
}
