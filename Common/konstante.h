#pragma once
/**
 * @file konstante.h
 * Vremenske konstante, limiti i opsezi ID-jeva (K2). Vrednosti su iz DIZAJN.md i
 * PODELA_RADA (odeljci 1 i 3). Menjati samo uz dogovor oba člana tima.
 */

#include <stdint.h>

namespace Konst {

// Vreme (ms)
constexpr uint32_t TICK_MS              = 100;    ///< perioda T_tajmer-a
constexpr uint32_t STATUS_SVAKIH_TICK   = 10;     ///< STATUS jednom u sekundi
constexpr uint32_t STATUS_ZASTAREO_MS   = 3000;   ///< čvor bez STATUS-a duže od ovoga je nedostupan (ispis u Izvoru)
constexpr uint32_t MARGINA_MS           = 300;    ///< skraćenje roka po nivou stabla
constexpr uint32_t ROK_UREDJAJA_MS      = 5000;   ///< rok_ms koji šalje uređaj
constexpr uint32_t CEKANJE_UREDJAJA_MS  = ROK_UREDJAJA_MS + MARGINA_MS;  ///< koliko uređaj čeka odgovor
constexpr uint32_t KARANTIN_MS          = 2000;   ///< snaga prekinute veze čeka pre oslobađanja
constexpr uint32_t POVEZIVANJE_PAUZA_MS = 1000;   ///< pauza između pokušaja connect() ka roditelju
constexpr uint32_t SELECT_TIMEOUT_MS    = 100;    ///< najduže čekanje select() u T_io
constexpr uint32_t TX_CEKANJE_MS        = 10;     ///< najduže čekanje T_send na writefds
constexpr uint32_t TX_SPOR_MS           = 5000;   ///< bafer koji se ne isprazni toliko dugo -> spor klijent
constexpr uint32_t GASENJE_SLANJE_MS    = 1000;   ///< koliko T_send prazni bafere pri gašenju

// Limiti
constexpr uint32_t MAX_VEZA_PO_TIO      = 63;         ///< 64. mesto u select() je soket za buđenje
constexpr uint32_t MAX_TIO_NITI         = 16;         ///< najviše T_io niti, tj. 16 * 63 = 1008 veza
constexpr int      LISTEN_RED           = 128;        ///< backlog za listen()
constexpr uint32_t RX_BAFER_B           = 4096;       ///< kružni bafer po vezi
constexpr uint32_t TX_MAX_B             = 64 * 1024;  ///< izlazni bafer veze preko ovoga -> spor klijent
constexpr uint32_t PRAG_VISKA_PROCENAT  = 30;         ///< podrazumevani prag vraćanja viška (H - U > 30% B)
constexpr uint32_t RED_POCETNI          = 256;        ///< početni kapacitet ulaznog i izlaznog reda
constexpr uint32_t RED_MAX              = 65536;      ///< najviše poruka u redu pre nego što Red_Stavi čeka
constexpr uint32_t TRAG_NAJVISE         = 200000;     ///< zapisa traga za T2 (oko 6 MB), --trag-najvise
constexpr uint32_t TRAG_NAJVISE_MAX     = 10000000;   ///< gornja granica za --trag-najvise

// ID-jevi: čvorovi i uređaji imaju odvojene opsege, a grane stabla nepreklapajuće opsege uređaja.
constexpr uint32_t ID_IZVORA            = 0;
constexpr uint32_t ID_AGREGATORA_MIN    = 1;
constexpr uint32_t ID_AGREGATORA_MAX    = 999;
constexpr uint32_t ID_UREDJAJA_MIN      = 1000;

}  // namespace Konst
