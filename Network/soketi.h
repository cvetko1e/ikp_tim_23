#pragma once
/**
 * @file soketi.h
 * Tanak sloj nad WinSock2 (K6): pokretanje WinSock-a, slušanje, povezivanje sa
 * ograničenim čekanjem, podešavanje veze i UDP buđenje niti koja čeka u select().
 * Izvor: DIZAJN.md (Niti i sinhronizacija) i PODELA_RADA (K6).
 *
 * Pravila:
 * - Funkcije ne bacaju izuzetke i ne ispisuju ništa. Grešku vraćaju kao false ili
 *   INVALID_SOCKET, a WSAGetLastError() ostaje postavljen kao posle neuspelog poziva.
 * - Funkcija koja ne uspe zatvara sve što je sama otvorila.
 * - Svi soketi veza (iz accept() i connect()) su neblokirajući i imaju TCP_NODELAY.
 */

#include "platforma.h"
#include "konfig.h"

/// WSAStartup(2.2). Ako vrati true, proces mora jednom pozvati Soket_Zavrsi.
bool Soket_Pokreni();

/// WSACleanup. Poziva se tačno jednom za svaki uspešan Soket_Pokreni.
void Soket_Zavrsi();

/// Uključuje neblokirajući režim (ioctlsocket, FIONBIO).
bool Soket_Neblokirajuci(SOCKET s);

/// Isključuje Nagle algoritam (TCP_NODELAY = 1), da ne kvari merenje kašnjenja.
bool Soket_BezKasnjenja(SOCKET s);

/// Podešava soket veze: neblokirajući režim i TCP_NODELAY.
bool Soket_PodesiVezu(SOCKET s);

/// TCP soket koji sluša na svim adresama (INADDR_ANY) i datom portu; port 0 znači da port
/// bira sistem. Postavlja SO_EXCLUSIVEADDRUSE, pa drugi proces ne može da preuzme port.
/// Soket je neblokirajući, pa accept() bez veze na čekanju vraća WSAEWOULDBLOCK.
/// Pri grešci vraća INVALID_SOCKET.
SOCKET Soket_Slusaj(uint16_t port, int backlog);

/// Lokalni port soketa (getsockname) u redosledu bajtova domaćina; 0 pri grešci.
/// Služi testovima koji slušaju na portu 0.
uint16_t Soket_LokalniPort(SOCKET s);

/// Povezuje se na adresu i čeka najviše `timeout_ms` (neblokirajući connect i select).
/// Vraća soket podešen kao Soket_PodesiVezu ili INVALID_SOCKET ako je veza odbijena, ako je
/// isteklo čekanje, ako IP nije ispravan ili pri drugoj grešci.
/// `prijemni_bafer_b` > 0 postavlja SO_RCVBUF pre connect(), pa važi od početka veze i Windows
/// ga ne povećava sam (spor klijent, PODELA T4-K1). 0 ostavlja podrazumevani bafer.
SOCKET Soket_Povezi(const AdresaIpPort* adresa, uint32_t timeout_ms,
                    uint32_t prijemni_bafer_b = 0);

/// accept() na slušajućem soketu. Novi soket podešava kao Soket_PodesiVezu; ako podešavanje
/// ne uspe, zatvara ga. Vraća INVALID_SOCKET kada nema veze na čekanju (WSAEWOULDBLOCK)
/// ili pri grešci.
SOCKET Soket_Prihvati(SOCKET slusa);

/// closesocket ako je soket važeći, pa postavlja *s = INVALID_SOCKET. Bezbedno dvaput.
void Soket_Zatvori(SOCKET* s);

/**
 * UDP soket za buđenje jedne niti. Vezan je na 127.0.0.1 i port koji bira sistem i
 * neblokirajući je. Nit ga drži u readfds pored svojih veza. Druga nit pozove
 * Budjenje_Posalji, pa se select() te niti odmah vraća.
 * Vlasnik je nit koja ga čita; ona ga zatvara tek kada ga više niko ne budi.
 */
struct Budjenje {
    SOCKET      soket;
    sockaddr_in adresa;  ///< 127.0.0.1:port na kom soket prima
};

/// Pravi soket za buđenje. Pri grešci vraća false, a b->soket je INVALID_SOCKET.
bool Budjenje_Napravi(Budjenje* b);

/// Šalje jedan bajt na soket za buđenje. Sme se zvati iz bilo koje niti, i više puta pre
/// nego što vlasnik isprazni soket. Vraća false samo pri grešci; WSAEWOULDBLOCK (pun prijemni
/// bafer, buđenje već čeka) smatra se uspehom.
bool Budjenje_Posalji(const Budjenje* b);

/// Čita i odbacuje sve bajtove koji čekaju na soketu za buđenje. Ne blokira.
void Budjenje_Isprazni(const Budjenje* b);

/// Zatvara soket za buđenje. Bezbedno dvaput.
void Budjenje_Zatvori(Budjenje* b);
