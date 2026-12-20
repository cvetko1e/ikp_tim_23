#include "konfig.h"

#include "konstante.h"

#include <stdio.h>
#include <string.h>

namespace {

/// Upisuje poruku o grešci u bafer pozivaoca (ako ga ima).
void PostaviGresku(char* greska, size_t kap, const char* poruka, const char* detalj)
{
    if (greska == nullptr || kap == 0) {
        return;
    }
    if (detalj != nullptr) {
        snprintf(greska, kap, "%s: %s", poruka, detalj);
    } else {
        snprintf(greska, kap, "%s", poruka);
    }
}

/// Da li je znak dekadna cifra.
bool JeCifra(char c)
{
    return c >= '0' && c <= '9';
}

/// Parsira niz cifara [pocetak, kraj) u uint64 bez prekoračenja preko uint32. Prazan niz nije dozvoljen.
bool ParsirajCifre(const char* pocetak, const char* kraj, uint64_t* vrednost)
{
    if (pocetak >= kraj) {
        return false;
    }
    uint64_t v = 0;
    for (const char* c = pocetak; c < kraj; ++c) {
        if (!JeCifra(*c)) {
            return false;
        }
        v = v * 10 + static_cast<uint64_t>(*c - '0');
        if (v > 0xFFFFFFFFull) {
            return false;
        }
    }
    *vrednost = v;
    return true;
}

/// Traži vrednost opcije: argv[*i + 1] mora postojati i ne sme biti sledeća opcija
/// (npr. "--csv --spor" je greška, a ne putanja "--spor"). Pomera *i na vrednost.
const char* UzmiVrednost(int argc, char** argv, int* i, char* greska, size_t kap)
{
    if (*i + 1 >= argc || strncmp(argv[*i + 1], "--", 2) == 0) {
        PostaviGresku(greska, kap, "nedostaje vrednost za opciju", argv[*i]);
        return nullptr;
    }
    ++*i;
    return argv[*i];
}

/// Opseg snage "KWmin-KWmax" ili jedna vrednost "KW" (min = max).
bool ParsirajOpsegKw(const char* tekst, SnagaW* min, SnagaW* max)
{
    const char* crtica = strchr(tekst, '-');
    if (crtica == nullptr) {
        if (!Konfig_ParsirajKw(tekst, min)) {
            return false;
        }
        *max = *min;
        return true;
    }
    char levo[32];
    const size_t duzina = static_cast<size_t>(crtica - tekst);
    if (duzina == 0 || duzina >= sizeof(levo)) {
        return false;
    }
    memcpy(levo, tekst, duzina);
    levo[duzina] = '\0';
    return Konfig_ParsirajKw(levo, min) && Konfig_ParsirajKw(crtica + 1, max) && *min <= *max;
}

}  // namespace

bool Konfig_ParsirajBroj(const char* tekst, uint32_t min, uint32_t max, uint32_t* broj)
{
    if (tekst == nullptr || broj == nullptr) {
        return false;
    }
    uint64_t v = 0;
    if (!ParsirajCifre(tekst, tekst + strlen(tekst), &v) || v < min || v > max) {
        return false;
    }
    *broj = static_cast<uint32_t>(v);
    return true;
}

bool Konfig_ParsirajKw(const char* tekst, SnagaW* vati)
{
    if (tekst == nullptr || vati == nullptr) {
        return false;
    }
    const char* kraj = tekst + strlen(tekst);
    const char* tacka = strchr(tekst, '.');
    const char* kraj_celog = tacka != nullptr ? tacka : kraj;

    uint64_t ceo = 0;
    if (!ParsirajCifre(tekst, kraj_celog, &ceo)) {
        return false;
    }
    uint64_t decimale = 0;
    if (tacka != nullptr) {
        const size_t broj_decimala = static_cast<size_t>(kraj - (tacka + 1));
        if (broj_decimala == 0 || broj_decimala > 3 || !ParsirajCifre(tacka + 1, kraj, &decimale)) {
            return false;
        }
        for (size_t i = broj_decimala; i < 3; ++i) {
            decimale *= 10;
        }
    }
    const uint64_t ukupno = ceo * 1000 + decimale;
    if (ukupno == 0 || ukupno > 0xFFFFFFFFull) {
        return false;
    }
    *vati = static_cast<SnagaW>(ukupno);
    return true;
}

bool Konfig_ParsirajAdresu(const char* tekst, AdresaIpPort* adresa)
{
    if (tekst == nullptr || adresa == nullptr) {
        return false;
    }
    const char* dvotacka = strrchr(tekst, ':');
    if (dvotacka == nullptr) {
        return false;
    }
    const size_t duzina_ip = static_cast<size_t>(dvotacka - tekst);
    if (duzina_ip < 7 || duzina_ip >= sizeof(adresa->ip)) {
        return false;
    }

    // IPv4 u tačkastom zapisu: tačno četiri broja 0–255, svaki sa 1–3 cifre.
    const char* deo = tekst;
    for (int okteta = 0; okteta < 4; ++okteta) {
        const char* kraj_dela = deo;
        while (kraj_dela < dvotacka && *kraj_dela != '.') {
            ++kraj_dela;
        }
        uint64_t v = 0;
        if (kraj_dela - deo > 3 || !ParsirajCifre(deo, kraj_dela, &v) || v > 255) {
            return false;
        }
        const bool poslednji = okteta == 3;
        if (poslednji != (kraj_dela == dvotacka)) {
            return false;
        }
        deo = kraj_dela + 1;
    }

    uint32_t port = 0;
    if (!Konfig_ParsirajBroj(dvotacka + 1, 1, 65535, &port)) {
        return false;
    }
    memcpy(adresa->ip, tekst, duzina_ip);
    adresa->ip[duzina_ip] = '\0';
    adresa->port = static_cast<uint16_t>(port);
    return true;
}

bool Konfig_Agregator(int argc, char** argv, KonfigAgregatora* k, char* greska, size_t kap)
{
    memset(k, 0, sizeof(*k));
    k->prag_viska_procenat = Konst::PRAG_VISKA_PROCENAT;
    k->trag_najvise = Konst::TRAG_NAJVISE;
    bool ima_id = false, ima_port = false, ima_budzet = false, ima_roditelja = false;

    for (int i = 1; i < argc; ++i) {
        const char* opcija = argv[i];
        const char* v = nullptr;
        uint32_t broj = 0;
        if (strcmp(opcija, "--id") == 0) {
            if ((v = UzmiVrednost(argc, argv, &i, greska, kap)) == nullptr) return false;
            if (!Konfig_ParsirajBroj(v, Konst::ID_AGREGATORA_MIN, Konst::ID_AGREGATORA_MAX, &k->id)) {
                PostaviGresku(greska, kap, "--id mora biti od 1 do 999", v);
                return false;
            }
            ima_id = true;
        } else if (strcmp(opcija, "--port") == 0) {
            if ((v = UzmiVrednost(argc, argv, &i, greska, kap)) == nullptr) return false;
            if (!Konfig_ParsirajBroj(v, 1, 65535, &broj)) {
                PostaviGresku(greska, kap, "neispravan --port", v);
                return false;
            }
            k->port = static_cast<uint16_t>(broj);
            ima_port = true;
        } else if (strcmp(opcija, "--budzet") == 0) {
            if ((v = UzmiVrednost(argc, argv, &i, greska, kap)) == nullptr) return false;
            if (!Konfig_ParsirajKw(v, &k->budzet)) {
                PostaviGresku(greska, kap, "neispravan --budzet (kW, do tri decimale)", v);
                return false;
            }
            ima_budzet = true;
        } else if (strcmp(opcija, "--roditelj") == 0) {
            if ((v = UzmiVrednost(argc, argv, &i, greska, kap)) == nullptr) return false;
            if (!Konfig_ParsirajAdresu(v, &k->roditelj)) {
                PostaviGresku(greska, kap, "neispravan --roditelj (IP:PORT)", v);
                return false;
            }
            ima_roditelja = true;
        } else if (strcmp(opcija, "--prag-viska") == 0) {
            if ((v = UzmiVrednost(argc, argv, &i, greska, kap)) == nullptr) return false;
            if (!Konfig_ParsirajBroj(v, 0, 100, &k->prag_viska_procenat)) {
                PostaviGresku(greska, kap, "--prag-viska mora biti od 0 do 100", v);
                return false;
            }
        } else if (strcmp(opcija, "--trag") == 0) {
            if ((v = UzmiVrednost(argc, argv, &i, greska, kap)) == nullptr) return false;
            const size_t duzina = strlen(v);
            if (duzina == 0 || duzina >= sizeof(k->trag)) {
                PostaviGresku(greska, kap, "neispravna putanja za --trag", v);
                return false;
            }
            memcpy(k->trag, v, duzina + 1);
        } else if (strcmp(opcija, "--trag-najvise") == 0) {
            if ((v = UzmiVrednost(argc, argv, &i, greska, kap)) == nullptr) return false;
            if (!Konfig_ParsirajBroj(v, 1, Konst::TRAG_NAJVISE_MAX, &k->trag_najvise)) {
                PostaviGresku(greska, kap, "--trag-najvise mora biti od 1 do 10000000", v);
                return false;
            }
        } else {
            PostaviGresku(greska, kap, "nepoznata opcija", opcija);
            return false;
        }
    }

    if (!ima_id || !ima_port || !ima_budzet || !ima_roditelja) {
        PostaviGresku(greska, kap, "obavezne opcije su --id, --port, --budzet i --roditelj", nullptr);
        return false;
    }
    return true;
}

bool Konfig_Izvor(int argc, char** argv, KonfigIzvora* k, char* greska, size_t kap)
{
    memset(k, 0, sizeof(*k));
    bool ima_port = false, ima_ukupno = false;

    for (int i = 1; i < argc; ++i) {
        const char* opcija = argv[i];
        const char* v = nullptr;
        uint32_t broj = 0;
        if (strcmp(opcija, "--port") == 0) {
            if ((v = UzmiVrednost(argc, argv, &i, greska, kap)) == nullptr) return false;
            if (!Konfig_ParsirajBroj(v, 1, 65535, &broj)) {
                PostaviGresku(greska, kap, "neispravan --port", v);
                return false;
            }
            k->port = static_cast<uint16_t>(broj);
            ima_port = true;
        } else if (strcmp(opcija, "--ukupno") == 0) {
            if ((v = UzmiVrednost(argc, argv, &i, greska, kap)) == nullptr) return false;
            if (!Konfig_ParsirajKw(v, &k->ukupno)) {
                PostaviGresku(greska, kap, "neispravno --ukupno (kW, do tri decimale)", v);
                return false;
            }
            ima_ukupno = true;
        } else if (strcmp(opcija, "--kasnjenje-ms") == 0) {
            if ((v = UzmiVrednost(argc, argv, &i, greska, kap)) == nullptr) return false;
            if (!Konfig_ParsirajBroj(v, 0, 60000, &k->kasnjenje_ms)) {
                PostaviGresku(greska, kap, "--kasnjenje-ms mora biti od 0 do 60000", v);
                return false;
            }
        } else {
            PostaviGresku(greska, kap, "nepoznata opcija", opcija);
            return false;
        }
    }

    if (!ima_port || !ima_ukupno) {
        PostaviGresku(greska, kap, "obavezne opcije su --port i --ukupno", nullptr);
        return false;
    }
    return true;
}

bool Konfig_Potrosac(int argc, char** argv, KonfigPotrosaca* k, char* greska, size_t kap)
{
    memset(k, 0, sizeof(*k));
    k->broj_uredjaja = 1;
    k->zahteva_po_uredjaju = 1;
    k->snaga_min = 1000;
    k->snaga_max = 10000;
    k->zadrzavanje_ms = 100;
    k->rok_ms = Konst::ROK_UREDJAJA_MS;
    k->spor_ms = 10000;
    k->krugova = 1;
    bool ima_agregator = false, ima_prvi_id = false;

    for (int i = 1; i < argc; ++i) {
        const char* opcija = argv[i];
        const char* v = nullptr;
        if (strcmp(opcija, "--agregator") == 0) {
            if ((v = UzmiVrednost(argc, argv, &i, greska, kap)) == nullptr) return false;
            if (!Konfig_ParsirajAdresu(v, &k->agregator)) {
                PostaviGresku(greska, kap, "neispravan --agregator (IP:PORT)", v);
                return false;
            }
            ima_agregator = true;
        } else if (strcmp(opcija, "--agregator2") == 0) {
            if ((v = UzmiVrednost(argc, argv, &i, greska, kap)) == nullptr) return false;
            if (!Konfig_ParsirajAdresu(v, &k->agregator2)) {
                PostaviGresku(greska, kap, "neispravan --agregator2 (IP:PORT)", v);
                return false;
            }
            k->ima_agregator2 = true;
        } else if (strcmp(opcija, "--prvi-id") == 0) {
            if ((v = UzmiVrednost(argc, argv, &i, greska, kap)) == nullptr) return false;
            if (!Konfig_ParsirajBroj(v, Konst::ID_UREDJAJA_MIN, 0xFFFFFFFFu, &k->prvi_id)) {
                PostaviGresku(greska, kap, "--prvi-id mora biti najmanje 1000", v);
                return false;
            }
            ima_prvi_id = true;
        } else if (strcmp(opcija, "--uredjaja") == 0) {
            if ((v = UzmiVrednost(argc, argv, &i, greska, kap)) == nullptr) return false;
            if (!Konfig_ParsirajBroj(v, 1, 10000, &k->broj_uredjaja)) {
                PostaviGresku(greska, kap, "--uredjaja mora biti od 1 do 10000", v);
                return false;
            }
        } else if (strcmp(opcija, "--zahteva") == 0) {
            if ((v = UzmiVrednost(argc, argv, &i, greska, kap)) == nullptr) return false;
            if (!Konfig_ParsirajBroj(v, 1, 1000000, &k->zahteva_po_uredjaju)) {
                PostaviGresku(greska, kap, "--zahteva mora biti od 1 do 1000000", v);
                return false;
            }
        } else if (strcmp(opcija, "--snaga") == 0) {
            if ((v = UzmiVrednost(argc, argv, &i, greska, kap)) == nullptr) return false;
            if (!ParsirajOpsegKw(v, &k->snaga_min, &k->snaga_max)) {
                PostaviGresku(greska, kap, "neispravna --snaga (KW ili KWmin-KWmax, min <= max)", v);
                return false;
            }
        } else if (strcmp(opcija, "--zadrzavanje-ms") == 0) {
            if ((v = UzmiVrednost(argc, argv, &i, greska, kap)) == nullptr) return false;
            if (!Konfig_ParsirajBroj(v, 0, 600000, &k->zadrzavanje_ms)) {
                PostaviGresku(greska, kap, "--zadrzavanje-ms mora biti od 0 do 600000", v);
                return false;
            }
        } else if (strcmp(opcija, "--rok-ms") == 0) {
            if ((v = UzmiVrednost(argc, argv, &i, greska, kap)) == nullptr) return false;
            if (!Konfig_ParsirajBroj(v, 1, 600000, &k->rok_ms)) {
                PostaviGresku(greska, kap, "--rok-ms mora biti od 1 do 600000", v);
                return false;
            }
        } else if (strcmp(opcija, "--spor") == 0) {
            k->spor_klijent = true;
        } else if (strcmp(opcija, "--spor-ms") == 0) {
            if ((v = UzmiVrednost(argc, argv, &i, greska, kap)) == nullptr) return false;
            if (!Konfig_ParsirajBroj(v, 1, 600000, &k->spor_ms)) {
                PostaviGresku(greska, kap, "--spor-ms mora biti od 1 do 600000", v);
                return false;
            }
        } else if (strcmp(opcija, "--krugova") == 0) {
            if ((v = UzmiVrednost(argc, argv, &i, greska, kap)) == nullptr) return false;
            if (!Konfig_ParsirajBroj(v, 1, 1000, &k->krugova)) {
                PostaviGresku(greska, kap, "--krugova mora biti od 1 do 1000", v);
                return false;
            }
        } else if (strcmp(opcija, "--pauza") == 0) {
            k->pauza = true;
        } else if (strcmp(opcija, "--csv") == 0) {
            if ((v = UzmiVrednost(argc, argv, &i, greska, kap)) == nullptr) return false;
            const size_t duzina = strlen(v);
            if (duzina == 0 || duzina >= sizeof(k->csv)) {
                PostaviGresku(greska, kap, "neispravna putanja za --csv", v);
                return false;
            }
            memcpy(k->csv, v, duzina + 1);
        } else {
            PostaviGresku(greska, kap, "nepoznata opcija", opcija);
            return false;
        }
    }

    if (!ima_agregator || !ima_prvi_id) {
        PostaviGresku(greska, kap, "obavezne opcije su --agregator i --prvi-id", nullptr);
        return false;
    }
    if (static_cast<uint64_t>(k->prvi_id) + k->broj_uredjaja - 1 > 0xFFFFFFFFull) {
        PostaviGresku(greska, kap, "opseg ID-jeva uređaja izlazi van uint32", nullptr);
        return false;
    }
    // Izveštaj sabira brojače svih uređaja u uint32_t.
    if (static_cast<uint64_t>(k->broj_uredjaja) * k->zahteva_po_uredjaju > 0xFFFFFFFFull) {
        PostaviGresku(greska, kap, "ukupan broj zahteva (uredjaja * zahteva) izlazi van uint32",
                      nullptr);
        return false;
    }
    return true;
}

const char* Konfig_Uputstvo(const char* program)
{
    if (program != nullptr && strcmp(program, "Agregator") == 0) {
        return "Agregator.exe --id N --port P --budzet KW --roditelj IP:PORT [--prag-viska PROCENAT]\n"
               "              [--trag PUTANJA] [--trag-najvise N]\n"
               "  --id            1-999, jedinstven u stablu\n"
               "  --budzet        budzet dela mreze u kW (do tri decimale)\n"
               "  --roditelj      adresa nadredjenog agregatora ili Izvora\n"
               "  --prag-viska    0-100, podrazumevano 30 (0 = odmah vraca sav visak)\n"
               "  --trag          CSV sa jednim redom po zahtevu (T2), upisuje se pri gasenju\n"
               "  --trag-najvise  koliko zahteva trag pamti, podrazumevano 200000\n"
               "Izlazni kod: 0 uredno gasenje bez prekrsaja, 1 greska, 2 pogresni argumenti,\n"
               "3 prekrsaj budzeta ili invarijante ne vaze pri gasenju.\n";
    }
    if (program != nullptr && strcmp(program, "Izvor") == 0) {
        return "Izvor.exe --port P --ukupno KW [--kasnjenje-ms N]\n"
               "  --ukupno        ukupna snaga koju Izvor odobrava korenu, u kW\n"
               "  --kasnjenje-ms  vestacko kasnjenje odgovora za test rokova (podrazumevano 0)\n";
    }
    return "Potrosac.exe --agregator IP:PORT [--agregator2 IP:PORT] --prvi-id N [--uredjaja N]\n"
           "             [--zahteva N] [--snaga KWmin-KWmax] [--zadrzavanje-ms N] [--rok-ms N]\n"
           "             [--spor] [--spor-ms N] [--krugova N] [--pauza] [--csv PUTANJA]\n"
           "  --agregator2      druga grana: prva polovina uredjaja ide na --agregator, ostali ovde\n"
           "  --prvi-id         ID prvog uredjaja (>= 1000); ostali su uzastopni\n"
           "  --uredjaja        broj uredjaja (niti), podrazumevano 1\n"
           "  --zahteva         zahteva po uredjaju, podrazumevano 1\n"
           "  --snaga           trazena snaga po zahtevu u kW, podrazumevano 1-10\n"
           "  --zadrzavanje-ms  koliko uredjaj drzi odobrenu snagu, podrazumevano 100\n"
           "  --rok-ms          rok u POWER_REQ, podrazumevano 5000 (uredjaj ceka rok + 300 ms)\n"
           "  --spor            spor klijent: posle prvog zahteva salje ostale i ne cita odgovore;\n"
           "                    da bi ga agregator odvojio, treba bar 6000 zahteva (npr. 10000)\n"
           "  --spor-ms         koliko spor klijent ne cita, podrazumevano 10000\n"
           "  --krugova         koliko puta se test ponavlja u istom procesu, podrazumevano 1\n"
           "  --pauza           posle svakog kruga ceka Enter (snimak UMDH)\n"
           "  --csv             jedan red po zahtevu (krug, uredjaj, req_id, ishod, vremena)\n"
           "Izlazni kod: 0 svi krugovi su prosli proveru, 1 greska, 2 pogresni argumenti,\n"
           "3 provera nije prosla ili je test prekinut. Uz --spor provera je da je agregator\n"
           "prekinuo vezu svakom uredjaju.\n";
}
