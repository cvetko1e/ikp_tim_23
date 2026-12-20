/**
 * @file test_konfig.cpp
 * Testovi parsiranja argumenata komandne linije (K2).
 */

#include "konfig.h"
#include "konstante.h"
#include "test_okvir.h"

#include <string.h>

#define ARGV(...) char* argv[] = {__VA_ARGS__}; const int argc = static_cast<int>(sizeof(argv) / sizeof(argv[0]))
#define A(s) const_cast<char*>(s)

TEST(Konfig_KwUVate)
{
    SnagaW w = 0;
    PROVERI(Konfig_ParsirajKw("50", &w));
    PROVERI_JEDNAKO(50000, w);
    PROVERI(Konfig_ParsirajKw("1.5", &w));
    PROVERI_JEDNAKO(1500, w);
    PROVERI(Konfig_ParsirajKw("0.001", &w));
    PROVERI_JEDNAKO(1, w);
    PROVERI(Konfig_ParsirajKw("2.25", &w));
    PROVERI_JEDNAKO(2250, w);
    PROVERI(Konfig_ParsirajKw("4294967.295", &w));
    PROVERI_JEDNAKO(4294967295ll, w);
}

TEST(Konfig_KwNeispravno)
{
    SnagaW w = 0;
    PROVERI(!Konfig_ParsirajKw("", &w));
    PROVERI(!Konfig_ParsirajKw("0", &w));
    PROVERI(!Konfig_ParsirajKw("0.000", &w));
    PROVERI(!Konfig_ParsirajKw("1.2345", &w));
    PROVERI(!Konfig_ParsirajKw("1.", &w));
    PROVERI(!Konfig_ParsirajKw(".5", &w));
    PROVERI(!Konfig_ParsirajKw("-1", &w));
    PROVERI(!Konfig_ParsirajKw("1,5", &w));
    PROVERI(!Konfig_ParsirajKw("abc", &w));
    PROVERI(!Konfig_ParsirajKw("4294967.296", &w));
    PROVERI(!Konfig_ParsirajKw("99999999999", &w));
}

TEST(Konfig_Adresa)
{
    AdresaIpPort a;
    PROVERI(Konfig_ParsirajAdresu("127.0.0.1:5000", &a));
    PROVERI(strcmp(a.ip, "127.0.0.1") == 0);
    PROVERI_JEDNAKO(5000, a.port);
    PROVERI(Konfig_ParsirajAdresu("255.255.255.255:65535", &a));
    PROVERI_JEDNAKO(65535, a.port);

    PROVERI(!Konfig_ParsirajAdresu("127.0.0.1", &a));
    PROVERI(!Konfig_ParsirajAdresu("127.0.0.1:0", &a));
    PROVERI(!Konfig_ParsirajAdresu("127.0.0.1:65536", &a));
    PROVERI(!Konfig_ParsirajAdresu("256.0.0.1:5000", &a));
    PROVERI(!Konfig_ParsirajAdresu("1.2.3:5000", &a));
    PROVERI(!Konfig_ParsirajAdresu("1.2.3.4.5:5000", &a));
    PROVERI(!Konfig_ParsirajAdresu("1..3.4:5000", &a));
    PROVERI(!Konfig_ParsirajAdresu("localhost:5000", &a));
}

TEST(Konfig_Broj)
{
    uint32_t b = 0;
    PROVERI(Konfig_ParsirajBroj("0", 0, 10, &b));
    PROVERI_JEDNAKO(0, b);
    PROVERI(Konfig_ParsirajBroj("4294967295", 0, 0xFFFFFFFFu, &b));
    PROVERI_JEDNAKO(4294967295ll, b);
    PROVERI(!Konfig_ParsirajBroj("4294967296", 0, 0xFFFFFFFFu, &b));
    PROVERI(!Konfig_ParsirajBroj("11", 0, 10, &b));
    PROVERI(!Konfig_ParsirajBroj("", 0, 10, &b));
    PROVERI(!Konfig_ParsirajBroj("+1", 0, 10, &b));
}

TEST(Konfig_AgregatorIspravno)
{
    ARGV(A("Agregator.exe"), A("--id"), A("3"), A("--port"), A("5003"), A("--budzet"), A("4000"),
         A("--roditelj"), A("127.0.0.1:5001"));
    KonfigAgregatora k;
    char greska[200] = "";
    PROVERI(Konfig_Agregator(argc, argv, &k, greska, sizeof(greska)));
    PROVERI_JEDNAKO(3, k.id);
    PROVERI_JEDNAKO(5003, k.port);
    PROVERI_JEDNAKO(4000000, k.budzet);
    PROVERI(strcmp(k.roditelj.ip, "127.0.0.1") == 0);
    PROVERI_JEDNAKO(5001, k.roditelj.port);
    PROVERI_JEDNAKO(Konst::PRAG_VISKA_PROCENAT, k.prag_viska_procenat);
    PROVERI_JEDNAKO(0, k.trag[0]);
    PROVERI_JEDNAKO(Konst::TRAG_NAJVISE, k.trag_najvise);
}

/// Trag za T2 (K11): putanja i broj zapisa, uz proveru granica.
TEST(Konfig_AgregatorTrag)
{
    KonfigAgregatora k;
    char greska[200] = "";
    {
        ARGV(A("Agregator.exe"), A("--id"), A("2"), A("--port"), A("6002"), A("--budzet"), A("50"),
             A("--roditelj"), A("127.0.0.1:6001"), A("--trag"), A("trag_2.csv"),
             A("--trag-najvise"), A("5000"));
        PROVERI(Konfig_Agregator(argc, argv, &k, greska, sizeof(greska)));
        PROVERI(strcmp(k.trag, "trag_2.csv") == 0);
        PROVERI_JEDNAKO(5000, k.trag_najvise);
    }
    {
        ARGV(A("Agregator.exe"), A("--id"), A("2"), A("--port"), A("6002"), A("--budzet"), A("50"),
             A("--roditelj"), A("127.0.0.1:6001"), A("--trag-najvise"), A("0"));
        PROVERI(!Konfig_Agregator(argc, argv, &k, greska, sizeof(greska)));
        PROVERI(strstr(greska, "--trag-najvise") != nullptr);
    }
    {
        ARGV(A("Agregator.exe"), A("--id"), A("2"), A("--port"), A("6002"), A("--budzet"), A("50"),
             A("--roditelj"), A("127.0.0.1:6001"), A("--trag-najvise"), A("10000001"));
        PROVERI(!Konfig_Agregator(argc, argv, &k, greska, sizeof(greska)));
    }
    {
        ARGV(A("Agregator.exe"), A("--id"), A("2"), A("--trag"), A("--port"));
        PROVERI(!Konfig_Agregator(argc, argv, &k, greska, sizeof(greska)));
    }
    {
        char dugacka[300];
        memset(dugacka, 'x', sizeof(dugacka) - 1);
        dugacka[sizeof(dugacka) - 1] = '\0';
        ARGV(A("Agregator.exe"), A("--trag"), dugacka);
        PROVERI(!Konfig_Agregator(argc, argv, &k, greska, sizeof(greska)));
        PROVERI(strstr(greska, "--trag") != nullptr);
    }
}

TEST(Konfig_AgregatorPragNula)
{
    ARGV(A("Agregator.exe"), A("--prag-viska"), A("0"), A("--id"), A("1"), A("--port"), A("5001"),
         A("--budzet"), A("8000"), A("--roditelj"), A("127.0.0.1:5000"));
    KonfigAgregatora k;
    char greska[200] = "";
    PROVERI(Konfig_Agregator(argc, argv, &k, greska, sizeof(greska)));
    PROVERI_JEDNAKO(0, k.prag_viska_procenat);
}

TEST(Konfig_AgregatorGreske)
{
    KonfigAgregatora k;
    char greska[200] = "";
    {
        ARGV(A("Agregator.exe"), A("--id"), A("3"), A("--port"), A("5003"), A("--budzet"), A("4000"));
        PROVERI(!Konfig_Agregator(argc, argv, &k, greska, sizeof(greska)));
        PROVERI(strstr(greska, "--roditelj") != nullptr);
    }
    {
        ARGV(A("Agregator.exe"), A("--id"), A("1000"), A("--port"), A("5003"), A("--budzet"), A("4000"),
             A("--roditelj"), A("127.0.0.1:5001"));
        PROVERI(!Konfig_Agregator(argc, argv, &k, greska, sizeof(greska)));
    }
    {
        ARGV(A("Agregator.exe"), A("--id"), A("3"), A("--nesto"), A("1"));
        PROVERI(!Konfig_Agregator(argc, argv, &k, greska, sizeof(greska)));
        PROVERI(strstr(greska, "--nesto") != nullptr);
    }
    {
        ARGV(A("Agregator.exe"), A("--id"));
        PROVERI(!Konfig_Agregator(argc, argv, &k, greska, sizeof(greska)));
    }
    {
        ARGV(A("Agregator.exe"), A("--id"), A("3"), A("--port"), A("5003"), A("--budzet"), A("4000"),
             A("--roditelj"), A("127.0.0.1:5001"), A("--prag-viska"), A("101"));
        PROVERI(!Konfig_Agregator(argc, argv, &k, greska, sizeof(greska)));
    }
}

TEST(Konfig_Izvor)
{
    KonfigIzvora k;
    char greska[200] = "";
    {
        ARGV(A("Izvor.exe"), A("--port"), A("5000"), A("--ukupno"), A("10000"));
        PROVERI(Konfig_Izvor(argc, argv, &k, greska, sizeof(greska)));
        PROVERI_JEDNAKO(5000, k.port);
        PROVERI_JEDNAKO(10000000, k.ukupno);
        PROVERI_JEDNAKO(0, k.kasnjenje_ms);
    }
    {
        ARGV(A("Izvor.exe"), A("--port"), A("5000"), A("--ukupno"), A("10"), A("--kasnjenje-ms"), A("4500"));
        PROVERI(Konfig_Izvor(argc, argv, &k, greska, sizeof(greska)));
        PROVERI_JEDNAKO(4500, k.kasnjenje_ms);
    }
    {
        ARGV(A("Izvor.exe"), A("--port"), A("5000"));
        PROVERI(!Konfig_Izvor(argc, argv, &k, greska, sizeof(greska)));
    }
}

TEST(Konfig_Potrosac)
{
    KonfigPotrosaca k;
    char greska[200] = "";
    {
        ARGV(A("Potrosac.exe"), A("--agregator"), A("127.0.0.1:5004"), A("--prvi-id"), A("2000"),
             A("--uredjaja"), A("100"), A("--zahteva"), A("100"), A("--snaga"), A("1-50"), A("--spor"),
             A("--csv"), A("rezultati.csv"));
        PROVERI(Konfig_Potrosac(argc, argv, &k, greska, sizeof(greska)));
        PROVERI_JEDNAKO(5004, k.agregator.port);
        PROVERI_JEDNAKO(2000, k.prvi_id);
        PROVERI_JEDNAKO(100, k.broj_uredjaja);
        PROVERI_JEDNAKO(100, k.zahteva_po_uredjaju);
        PROVERI_JEDNAKO(1000, k.snaga_min);
        PROVERI_JEDNAKO(50000, k.snaga_max);
        PROVERI_JEDNAKO(Konst::ROK_UREDJAJA_MS, k.rok_ms);
        PROVERI(k.spor_klijent);
        PROVERI(strcmp(k.csv, "rezultati.csv") == 0);
    }
    {
        ARGV(A("Potrosac.exe"), A("--agregator"), A("127.0.0.1:5004"), A("--prvi-id"), A("1000"),
             A("--snaga"), A("2.5"));
        PROVERI(Konfig_Potrosac(argc, argv, &k, greska, sizeof(greska)));
        PROVERI_JEDNAKO(2500, k.snaga_min);
        PROVERI_JEDNAKO(2500, k.snaga_max);
        PROVERI(!k.spor_klijent);
    }
    {
        ARGV(A("Potrosac.exe"), A("--agregator"), A("127.0.0.1:5004"), A("--prvi-id"), A("999"));
        PROVERI(!Konfig_Potrosac(argc, argv, &k, greska, sizeof(greska)));
    }
    {
        ARGV(A("Potrosac.exe"), A("--agregator"), A("127.0.0.1:5004"), A("--prvi-id"), A("1000"),
             A("--snaga"), A("5-1"));
        PROVERI(!Konfig_Potrosac(argc, argv, &k, greska, sizeof(greska)));
    }
    {
        ARGV(A("Potrosac.exe"), A("--agregator"), A("127.0.0.1:5004"), A("--prvi-id"), A("4294967295"),
             A("--uredjaja"), A("2"));
        PROVERI(!Konfig_Potrosac(argc, argv, &k, greska, sizeof(greska)));
    }
}

TEST(Konfig_PotrosacOpcijeK10)
{
    KonfigPotrosaca k;
    char greska[200] = "";
    {
        ARGV(A("Potrosac.exe"), A("--agregator"), A("127.0.0.1:5004"), A("--prvi-id"), A("1000"));
        PROVERI(Konfig_Potrosac(argc, argv, &k, greska, sizeof(greska)));
        PROVERI(!k.ima_agregator2);
        PROVERI_JEDNAKO(10000, k.spor_ms);
        PROVERI_JEDNAKO(1, k.krugova);
        PROVERI(!k.pauza);
    }
    {
        ARGV(A("Potrosac.exe"), A("--agregator"), A("127.0.0.1:5004"), A("--agregator2"),
             A("127.0.0.1:5007"), A("--prvi-id"), A("1000"), A("--spor"), A("--spor-ms"), A("7000"),
             A("--krugova"), A("3"), A("--pauza"));
        PROVERI(Konfig_Potrosac(argc, argv, &k, greska, sizeof(greska)));
        PROVERI(k.ima_agregator2);
        PROVERI_JEDNAKO(5007, k.agregator2.port);
        PROVERI(strcmp(k.agregator2.ip, "127.0.0.1") == 0);
        PROVERI(k.spor_klijent);
        PROVERI_JEDNAKO(7000, k.spor_ms);
        PROVERI_JEDNAKO(3, k.krugova);
        PROVERI(k.pauza);
    }
    {
        ARGV(A("Potrosac.exe"), A("--agregator"), A("127.0.0.1:5004"), A("--prvi-id"), A("1000"),
             A("--agregator2"), A("127.0.0.1"));
        PROVERI(!Konfig_Potrosac(argc, argv, &k, greska, sizeof(greska)));
    }
    {
        ARGV(A("Potrosac.exe"), A("--agregator"), A("127.0.0.1:5004"), A("--prvi-id"), A("1000"),
             A("--krugova"), A("0"));
        PROVERI(!Konfig_Potrosac(argc, argv, &k, greska, sizeof(greska)));
    }
    {
        ARGV(A("Potrosac.exe"), A("--agregator"), A("127.0.0.1:5004"), A("--prvi-id"), A("1000"),
             A("--spor-ms"), A("0"));
        PROVERI(!Konfig_Potrosac(argc, argv, &k, greska, sizeof(greska)));
    }
    {
        // 10.000 * 1.000.000 zahteva ne staje u uint32_t brojače izveštaja.
        ARGV(A("Potrosac.exe"), A("--agregator"), A("127.0.0.1:5004"), A("--prvi-id"), A("1000"),
             A("--uredjaja"), A("10000"), A("--zahteva"), A("1000000"));
        PROVERI(!Konfig_Potrosac(argc, argv, &k, greska, sizeof(greska)));
    }
}

TEST(Konfig_OpcijaNijeVrednost)
{
    // "--csv --spor": --spor je sledeća opcija, a ne putanja za --csv.
    KonfigPotrosaca k;
    char greska[200] = "";
    ARGV(A("Potrosac.exe"), A("--agregator"), A("127.0.0.1:5000"), A("--prvi-id"), A("1000"),
         A("--csv"), A("--spor"));
    PROVERI(!Konfig_Potrosac(argc, argv, &k, greska, sizeof(greska)));
    PROVERI(strstr(greska, "--csv") != nullptr);
}

TEST(Tipovi_NapraviAktiviraTeloTipa)
{
    const Poruka ack = Poruka_Napravi(TipPoruke::REGISTER_ACK);
    PROVERI(ack.telo.ack.status == StatusRegistracije::PRIHVACEN);
    PROVERI_JEDNAKO(0, ack.telo.ack.parent_id);
    const Poruka status = Poruka_Napravi(TipPoruke::STATUS);
    PROVERI_JEDNAKO(0, status.telo.status.W);
    PROVERI_JEDNAKO(0, status.telo.status.br_dece);
}
