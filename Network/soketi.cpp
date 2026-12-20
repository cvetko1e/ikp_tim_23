/**
 * @file soketi.cpp
 * Sloj nad WinSock2 (K6). Opis funkcija i pravila grešaka je u soketi.h.
 */

#include "soketi.h"

/// Zatvara soket posle neuspelog poziva i čuva prvobitnu WinSock grešku za pozivaoca.
static SOCKET ZatvoriUzGresku(SOCKET s)
{
    const int greska = WSAGetLastError();
    closesocket(s);
    WSASetLastError(greska);
    return INVALID_SOCKET;
}

/// Uključuje logičku opciju soketa i vraća da li je poziv uspeo.
static bool UkljuciOpciju(SOCKET s, int nivo, int opcija)
{
    const int jedan = 1;
    return setsockopt(s, nivo, opcija, reinterpret_cast<const char*>(&jedan),
                      static_cast<int>(sizeof(jedan))) == 0;
}

bool Soket_Pokreni()
{
    const WORD verzija = MAKEWORD(2, 2);
    WSADATA podaci;
    const int greska = WSAStartup(verzija, &podaci);
    if (greska != 0) {
        WSASetLastError(greska);
        return false;
    }
    if (podaci.wVersion != verzija) {
        WSACleanup();
        WSASetLastError(WSAVERNOTSUPPORTED);
        return false;
    }
    return true;
}

void Soket_Zavrsi()
{
    WSACleanup();
}

bool Soket_Neblokirajuci(SOCKET s)
{
    u_long ukljuceno = 1;
    return ioctlsocket(s, static_cast<long>(FIONBIO), &ukljuceno) == 0;
}

bool Soket_BezKasnjenja(SOCKET s)
{
    return UkljuciOpciju(s, IPPROTO_TCP, TCP_NODELAY);
}

bool Soket_PodesiVezu(SOCKET s)
{
    return Soket_Neblokirajuci(s) && Soket_BezKasnjenja(s);
}

SOCKET Soket_Slusaj(uint16_t port, int backlog)
{
    const SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) {
        return INVALID_SOCKET;
    }

    sockaddr_in adresa = {};
    adresa.sin_family = AF_INET;
    adresa.sin_addr.s_addr = htonl(INADDR_ANY);
    adresa.sin_port = htons(port);
    if (!UkljuciOpciju(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE) ||
        bind(s, reinterpret_cast<const sockaddr*>(&adresa), static_cast<int>(sizeof(adresa))) == SOCKET_ERROR ||
        listen(s, backlog) == SOCKET_ERROR || !Soket_Neblokirajuci(s)) {
        return ZatvoriUzGresku(s);
    }
    return s;
}

uint16_t Soket_LokalniPort(SOCKET s)
{
    sockaddr_in adresa = {};
    int duzina = static_cast<int>(sizeof(adresa));
    if (getsockname(s, reinterpret_cast<sockaddr*>(&adresa), &duzina) == SOCKET_ERROR) {
        return 0;
    }
    return ntohs(adresa.sin_port);
}

/// Čeka ishod neblokirajućeg connect(). WinSock prijavljuje odbijenu vezu u exceptfds.
static bool SacekajPovezivanje(SOCKET s, uint32_t timeout_ms)
{
    fd_set upis, izuzeci;
    FD_ZERO(&upis);
    FD_ZERO(&izuzeci);
    FD_SET(s, &upis);
    FD_SET(s, &izuzeci);
    timeval vreme = {static_cast<long>(timeout_ms / 1000),
                     static_cast<long>((timeout_ms % 1000) * 1000)};
    const int spremno = select(0, nullptr, &upis, &izuzeci, &vreme);
    if (spremno == SOCKET_ERROR) {
        return false;
    }
    if (spremno == 0) {
        WSASetLastError(WSAETIMEDOUT);
        return false;
    }

    int greska = 0;
    int duzina = static_cast<int>(sizeof(greska));
    if (getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&greska), &duzina) == SOCKET_ERROR) {
        return false;
    }
    if (greska != 0 || FD_ISSET(s, &izuzeci)) {
        WSASetLastError(greska != 0 ? greska : WSAECONNREFUSED);
        return false;
    }
    return true;
}

SOCKET Soket_Povezi(const AdresaIpPort* adresa, uint32_t timeout_ms, uint32_t prijemni_bafer_b)
{
    sockaddr_in cilj = {};
    cilj.sin_family = AF_INET;
    cilj.sin_port = htons(adresa->port);
    const int ishod = inet_pton(AF_INET, adresa->ip, &cilj.sin_addr);
    if (ishod != 1) {
        if (ishod == 0) {
            WSASetLastError(WSAEINVAL);
        }
        return INVALID_SOCKET;
    }

    const SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) {
        return INVALID_SOCKET;
    }
    if (!Soket_Neblokirajuci(s)) {
        return ZatvoriUzGresku(s);
    }
    if (prijemni_bafer_b > 0) {
        const int velicina = static_cast<int>(prijemni_bafer_b);
        if (setsockopt(s, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&velicina),
                       static_cast<int>(sizeof(velicina))) != 0) {
            return ZatvoriUzGresku(s);
        }
    }
    if (connect(s, reinterpret_cast<const sockaddr*>(&cilj), static_cast<int>(sizeof(cilj))) == SOCKET_ERROR) {
        if (WSAGetLastError() != WSAEWOULDBLOCK || !SacekajPovezivanje(s, timeout_ms)) {
            return ZatvoriUzGresku(s);
        }
    }
    if (!Soket_BezKasnjenja(s)) {
        return ZatvoriUzGresku(s);
    }
    return s;
}

SOCKET Soket_Prihvati(SOCKET slusa)
{
    const SOCKET s = accept(slusa, nullptr, nullptr);
    if (s != INVALID_SOCKET && !Soket_PodesiVezu(s)) {
        return ZatvoriUzGresku(s);
    }
    return s;
}

void Soket_Zatvori(SOCKET* s)
{
    if (*s != INVALID_SOCKET) {
        closesocket(*s);
        *s = INVALID_SOCKET;
    }
}

bool Budjenje_Napravi(Budjenje* b)
{
    b->soket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (b->soket == INVALID_SOCKET) {
        return false;
    }

    b->adresa = {};
    b->adresa.sin_family = AF_INET;
    b->adresa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int duzina = static_cast<int>(sizeof(b->adresa));
    if (bind(b->soket, reinterpret_cast<const sockaddr*>(&b->adresa), duzina) == SOCKET_ERROR ||
        getsockname(b->soket, reinterpret_cast<sockaddr*>(&b->adresa), &duzina) == SOCKET_ERROR ||
        !Soket_Neblokirajuci(b->soket)) {
        b->soket = ZatvoriUzGresku(b->soket);
        return false;
    }
    return true;
}

bool Budjenje_Posalji(const Budjenje* b)
{
    const char bajt = 1;
    const int poslato = sendto(b->soket, &bajt, 1, 0, reinterpret_cast<const sockaddr*>(&b->adresa),
                               static_cast<int>(sizeof(b->adresa)));
    return poslato == 1 || (poslato == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK);
}

void Budjenje_Isprazni(const Budjenje* b)
{
    char bajt;
    while (recvfrom(b->soket, &bajt, 1, 0, nullptr, nullptr) != SOCKET_ERROR) {
        // WSAEWOULDBLOCK znači da je soket prazan. I svaka druga greška prekida petlju.
    }
}

void Budjenje_Zatvori(Budjenje* b)
{
    Soket_Zatvori(&b->soket);
}
