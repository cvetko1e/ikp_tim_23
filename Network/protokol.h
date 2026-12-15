#pragma once
/**
 * @file protokol.h
 * Mrežni format poruka (K5). Izvor: DIZAJN.md, odeljak Format poruka.
 *
 * Poruka = zaglavlje od 4 B (tip: uint16, duzina tela: uint16) + telo fiksne dužine po tipu.
 * Svi celi brojevi su u network byte order (big-endian), isto kao posle htons/htonl.
 * Polja se serijalizuju jedno po jedno, nikad kao memorijska slika C strukture.
 * Interne poruke (TICK, DISCONNECT, ...) nikad ne idu preko mreže i ne mogu se serijalizovati.
 */

#include "kruzni_bafer.h"
#include "tipovi.h"

constexpr int ZAGLAVLJE_B          = 4;
constexpr int TELO_REGISTER_B      = 9;
constexpr int TELO_REGISTER_ACK_B  = 5;
constexpr int TELO_POWER_REQ_B     = 12;
constexpr int TELO_POWER_RESP_B    = 10;
constexpr int TELO_RELEASE_B       = 8;
constexpr int TELO_STATUS_B        = 32;
constexpr int TELO_REVOKE_B        = 1;
constexpr int MAX_PORUKA_B         = ZAGLAVLJE_B + TELO_STATUS_B;  ///< 36 B, najduža poruka

/// Dužina tela za mrežni tip, ili -1 za interni i nepoznat tip.
int Protokol_DuzinaTela(TipPoruke tip);

/// Upisuje zaglavlje i telo poruke u `buf`.
/// Vraća ukupan broj upisanih bajtova (ZAGLAVLJE_B + dužina tela), ili -1 ako je tip interni
/// ili nepoznat, ako `buf` nema dovoljno mesta ili ako polje enum tipa (tip_klijenta, status,
/// odobreno, razlog) ima vrednost koju format ne dozvoljava. Pri -1 sadržaj buf-a nije definisan.
int Protokol_Serijalizuj(const Poruka* p, uint8_t* buf, int kapacitet);

/// Vadi jednu celu poruku sa početka rx bafera.
///   1  poruka je u *p i uklonjena je iz bafera. Popunjeni su tip i telo; lokalna polja su
///      kao posle Poruka_Napravi (veza = {INVALID_SOCKET, 0}, vreme_prijema_ms = 0, trag = 0),
///      a postavlja ih T_io
///   0  u baferu još nema cele poruke; bafer se ne menja
///  -1  greška formata: nepoznat ili interni tip, pogrešna dužina za tip ili nedozvoljena
///      vrednost polja; bafer se ne menja, a vezu treba zatvoriti
/// Smer poruke i dozvoljenost u datom stanju veze proverava obrada (A4, A6), ne protokol.
int Protokol_Izvuci(KruzniBafer* rx, Poruka* p);
