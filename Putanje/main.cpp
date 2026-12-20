/**
 * @file main.cpp
 * Putanje: alat za stress test 2 (A7, PODELA_RADA T2). Spaja CSV Potrošača sa tragovima čvorova,
 * razdvaja zahteve koje je odobrio ulazni agregator, koren ili Izvor i za svaku grupu ispisuje
 * kašnjenje. Pravila spajanja su u Network/putanja.h. Ne koristi mrežu.
 *
 * Izlazni kod: 0 uspeh, 1 greška pri čitanju ili pisanju, 2 pogrešni argumenti, 3 nema dovoljno
 * uzoraka u ciljnoj grupi (--cilj), pa test treba ponoviti.
 */

#include "platforma.h"
#include "konfig.h"
#include "konstante.h"
#include "putanja.h"

#include <stdio.h>
#include <string.h>

namespace {

const char UPUTSTVO[] =
    "Putanje.exe --koren ID --potrosac CSV [--potrosac CSV ...] --trag CSV [--trag CSV ...]\n"
    "            [--izlaz CSV] [--zahtev UREDJAJ:REQ_ID] [--cilj GRUPA] [--najmanje N]\n"
    "  --koren     ID korena stabla; njegov upit ide Izvoru\n"
    "  --potrosac  fajl koji je Potrosac.exe napravio uz --csv\n"
    "  --trag      trag jednog agregatora; treba navesti tragove svih cvorova od ulaznog do korena\n"
    "  --izlaz     upisuje jedan red po zahtevu, sa grupom i putanjom\n"
    "  --zahtev    ispisuje trag jednog zahteva kroz sve nivoe\n"
    "  --cilj      grupa koju test meri: lokalno, koren ili izvor\n"
    "  --najmanje  najmanji broj uzoraka u toj grupi po ulaznom agregatoru, podrazumevano 1\n"
    "Izlazni kod: 0 uspeh, 1 greska, 2 pogresni argumenti, 3 nema dovoljno uzoraka u grupi.\n";

struct Argumenti {
    uint32_t     koren;
    uint32_t     potrosaca;
    uint32_t     tragova;
    const char*  izlaz;
    bool         ima_zahtev;
    uint32_t     uredjaj;
    uint32_t     req_id;
    bool         ima_cilj;
    GrupaPutanje cilj;
    uint32_t     najmanje;
};

/// "1003:5" -> uređaj 1003, req_id 5.
bool ParsirajZahtev(const char* tekst, Argumenti* a)
{
    const char* dvotacka = strchr(tekst, ':');
    char uredjaj[16];
    if (dvotacka == nullptr || static_cast<size_t>(dvotacka - tekst) >= sizeof(uredjaj)) {
        return false;
    }
    memcpy(uredjaj, tekst, static_cast<size_t>(dvotacka - tekst));
    uredjaj[dvotacka - tekst] = '\0';
    return Konfig_ParsirajBroj(uredjaj, 0, UINT32_MAX, &a->uredjaj) &&
           Konfig_ParsirajBroj(dvotacka + 1, 1, UINT32_MAX, &a->req_id);
}

bool ParsirajCilj(const char* tekst, GrupaPutanje* cilj)
{
    const GrupaPutanje dozvoljene[] = {GrupaPutanje::LOKALNO, GrupaPutanje::KOREN,
                                       GrupaPutanje::IZVOR};
    for (const GrupaPutanje grupa : dozvoljene) {
        if (strcmp(tekst, Grupa_Ime(grupa)) == 0) {
            *cilj = grupa;
            return true;
        }
    }
    return false;
}

/// Svaka opcija ima vrednost, pa se argumenti čitaju u parovima. Fajlovi se ovde samo broje.
bool ParsirajArgumente(int argc, char** argv, Argumenti* a)
{
    *a = {};
    a->najmanje = 1;
    for (int i = 1; i < argc; i += 2) {
        const char* opcija = argv[i];
        if (i + 1 >= argc || strncmp(argv[i + 1], "--", 2) == 0) {
            fprintf(stderr, "Greska: nedostaje vrednost za opciju: %s\n\n", opcija);
            return false;
        }
        const char* v = argv[i + 1];
        bool ok = true;
        if (strcmp(opcija, "--koren") == 0) {
            ok = Konfig_ParsirajBroj(v, Konst::ID_AGREGATORA_MIN, Konst::ID_AGREGATORA_MAX,
                                     &a->koren);
        } else if (strcmp(opcija, "--potrosac") == 0) {
            ++a->potrosaca;
        } else if (strcmp(opcija, "--trag") == 0) {
            ++a->tragova;
        } else if (strcmp(opcija, "--izlaz") == 0) {
            a->izlaz = v;
        } else if (strcmp(opcija, "--zahtev") == 0) {
            ok = a->ima_zahtev = ParsirajZahtev(v, a);
        } else if (strcmp(opcija, "--cilj") == 0) {
            ok = a->ima_cilj = ParsirajCilj(v, &a->cilj);
        } else if (strcmp(opcija, "--najmanje") == 0) {
            ok = Konfig_ParsirajBroj(v, 1, UINT32_MAX, &a->najmanje);
        } else {
            fprintf(stderr, "Greska: nepoznata opcija: %s\n\n", opcija);
            return false;
        }
        if (!ok) {
            fprintf(stderr, "Greska: neispravna vrednost za %s: %s\n\n", opcija, v);
            return false;
        }
    }
    if (a->koren == 0 || a->potrosaca == 0 || a->tragova == 0) {
        fprintf(stderr, "Greska: --koren, --potrosac i --trag su obavezni\n\n");
        return false;
    }
    return true;
}

/// Da li --izlaz nije nijedan od ulaznih fajlova. Poredi stvarne fajlove, pa različiti zapisi
/// putanje i hard linkovi ne mogu da sakriju ulaz.
bool OdvojenIzlaz(int argc, char** argv, const char* izlaz)
{
    if (izlaz == nullptr) {
        return true;
    }
    const DWORD deljenje = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    HANDLE h = CreateFileA(izlaz, 0, deljenje, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        // Kada ni folder ne postoji, grešku prijavljuje upis.
        const DWORD kod = GetLastError();
        return kod == ERROR_FILE_NOT_FOUND || kod == ERROR_PATH_NOT_FOUND;
    }
    BY_HANDLE_FILE_INFORMATION cilj = {};
    const bool procitan = GetFileInformationByHandle(h, &cilj) != 0;
    CloseHandle(h);
    if (!procitan) {
        return false;
    }
    for (int i = 1; i + 1 < argc; i += 2) {
        if (strcmp(argv[i], "--potrosac") != 0 && strcmp(argv[i], "--trag") != 0) {
            continue;
        }
        h = CreateFileA(argv[i + 1], 0, deljenje, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            return false;
        }
        BY_HANDLE_FILE_INFORMATION ulaz = {};
        const bool ok = GetFileInformationByHandle(h, &ulaz) != 0;
        CloseHandle(h);
        if (!ok || (ulaz.dwVolumeSerialNumber == cilj.dwVolumeSerialNumber &&
                    ulaz.nFileIndexHigh == cilj.nFileIndexHigh &&
                    ulaz.nFileIndexLow == cilj.nFileIndexLow)) {
            return false;
        }
    }
    return true;
}

/// Učitava sve fajlove navedene u argumentima.
bool Ucitaj(Putanje* p, int argc, char** argv)
{
    char greska[400];
    for (int i = 1; i + 1 < argc; i += 2) {
        bool ok = true;
        if (strcmp(argv[i], "--potrosac") == 0) {
            ok = Putanje_UcitajPotrosac(p, argv[i + 1], greska, sizeof(greska));
        } else if (strcmp(argv[i], "--trag") == 0) {
            ok = Putanje_UcitajTrag(p, argv[i + 1], greska, sizeof(greska));
        }
        if (!ok) {
            fprintf(stderr, "Greska: %s\n", greska);
            return false;
        }
    }
    return true;
}

/// Ispisuje i upisuje sve što je traženo. Vraća izlazni kod.
int Prikazi(const Putanje* p, const Argumenti* a)
{
    if (p->stari_trag) {
        fprintf(stderr, "Upozorenje: stari trag bez odgovor_req_id ne dokazuje da je "
                        "odobrenje zavisilo od odgovora roditelja.\n");
    }
    if (!Putanje_IspisiIzvestaj(stdout, p)) {
        fprintf(stderr, "Greska: nema memorije za izvestaj\n");
        return 1;
    }
    const uint32_t bez_putanje = Putanje_Broj(p, GrupaPutanje::BEZ_PUTANJE, 0);
    if (bez_putanje > 0) {
        printf("Upozorenje: %u odobrenih zahteva nema dokazanu putanju. Proveriti da li su "
               "navedeni\ntragovi svih cvorova i da li su iz istog merenja.\n", bez_putanje);
    }
    if (a->ima_zahtev && Putanje_IspisiZahtev(stdout, p, a->uredjaj, a->req_id) == 0) {
        fprintf(stderr, "Greska: zahtev %u:%u nije nadjen\n", a->uredjaj, a->req_id);
        return 1;
    }
    if (a->izlaz != nullptr) {
        if (!Putanje_UpisiCsv(p, a->izlaz)) {
            fprintf(stderr, "Greska: CSV nije upisan: %s\n", a->izlaz);
            return 1;
        }
        printf("CSV: %s\n", a->izlaz);
    }
    if (a->ima_cilj) {
        const bool dostignut = Putanje_CiljDostignut(p, a->cilj, a->najmanje);
        printf("Cilj: bar %u uzoraka u grupi %s po ulaznom agregatoru: %s\n", a->najmanje,
               Grupa_Ime(a->cilj), dostignut ? "DA" : "NE, ponoviti test");
        return dostignut ? 0 : 3;
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv)
{
    Argumenti a;
    if (!ParsirajArgumente(argc, argv, &a)) {
        fprintf(stderr, "%s", UPUTSTVO);
        return 2;
    }
    Putanje p;
    if (!Putanje_Inicijalizuj(&p, a.koren)) {
        fprintf(stderr, "Greska: nema memorije\n");
        return 1;
    }
    int izlaz = 1;
    if (Ucitaj(&p, argc, argv)) {
        const char* greska = Putanje_Odredi(&p);
        if (greska != nullptr) {
            fprintf(stderr, "Greska: %s\n", greska);
        } else if (!OdvojenIzlaz(argc, argv, a.izlaz)) {
            fprintf(stderr, "Greska: izlaz se poklapa sa ulazom ili se ne moze proveriti\n");
        } else {
            izlaz = Prikazi(&p, &a);
        }
    }
    Putanje_Oslobodi(&p);
    return izlaz;
}
