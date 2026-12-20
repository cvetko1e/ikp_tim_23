# IKP – Projekat 23: Agregator / raspoređivač snage

Tim 23: Konstantin i Aleksa. Dizajn je u [DIZAJN.md](DIZAJN.md), a podela rada i faze M0–M4
su u dokumentu PODELA_RADA.

## Struktura

| Folder | Vrsta | Sadržaj |
|-|-|-|
| `Common/` | statička biblioteka | zajednički tipovi i konstante, konfiguracija, strukture podataka (kružni bafer, red, ...), T_tajmer (K9) |
| `Network/` | statička biblioteka | protokol (serijalizacija poruka), soketi i buđenje (K6), T_accept i T_io (K7), T_send (K8), T_roditelj i životni ciklus čvora (K9), nit uređaja i izveštaj Potrošača (K10), spajanje traga za stress test 2 (A7) |
| `Agregator/` | program | isti `.exe` za koren, region i podregion |
| `Izvor/` | program | Data destination, priključen na koren |
| `Potrosac/` | program | simulator uređaja (Data source) |
| `Putanje/` | program | alat za stress test 2: spaja CSV Potrošača sa tragovima čvorova (A7) |
| `Dokumentacija/` | dokumentacija | šest poglavlja (Markdown), slike, objedinjen DOCX i PDF i sirovi rezultati merenja |
| `Tests/` | program | testovi svih struktura podataka i modula |
| `alati/` | skripte | `build_mingw.sh` za brzu proveru bez Visual Studio-a, `stablo.bat` pokreće celo stablo (K11), `merenja/` skripte za T1, T3 i T4-K |

`Common` ne zavisi od `Network`. Programi i testovi zavise od obe biblioteke.

## Pokretanje Agregatora

```
Agregator.exe --id N --port P --budzet KW --roditelj IP:PORT [--prag-viska PROCENAT]
              [--trag PUTANJA] [--trag-najvise N]
```

Agregator se povezuje sa roditeljem (drugi Agregator ili Izvor). Između početaka dva pokušaja
prođe najmanje 1 s, i kada roditelj odbije registraciju (dupli ID). Posle prekida veze se sam
ponovo poveže, 2 s posle prekida. T_obrada je Aleksina obrada (A4, A5, `Common/obrada.h`):
budžet, rokovi, prekidi i karantin. Gasi se tasterom `q` ili sa Ctrl+C (uredno gašenje,
DIZAJN.md). Posle gašenja ispisuje završno stanje (B, H, U, R, W), brojače i proveru
invarijanti. Uz `--trag` upisuje i trag zahteva za T2 (jedan red po zahtevu). Izlazni kod je 0
pri urednom gašenju, a 3 ako je bilo prekršaja budžeta ili invarijante ne važe.

Primer sa dva agregatora na jednom računaru (koren čeka Izvor i pokušava da se poveže):

```
Agregator.exe --id 1 --port 6001 --budzet 100 --roditelj 127.0.0.1:6000
Agregator.exe --id 2 --port 6002 --budzet 50 --roditelj 127.0.0.1:6001
```

## Celo stablo (K11)

`alati\stablo.bat [FOLDER_SA_EXE]` pokreće stablo iz PODELA_RADA, svaki program u svom
prozoru: Izvor, koren (ID 1), Region 1 (ID 2) i Region 2 (ID 3) ispod korena, Podregion (ID 4)
ispod Regiona 2 i Potrošač sa dve grupe uređaja. Prva polovina uređaja ide na Region 1, a
ostali na Podregion, pa sve niti kreću zajedno (T1). Podrazumevani folder je `x64\Debug`.
Portovi (6000–6004), budžeti, broj uređaja i zahteva podešavaju se na vrhu skripte, a `TRAG=1`
uključuje trag na svakom agregatoru. CSV i tragovi idu u `rezultati\`. Potreban je Izvor iz
A6 (T_prijem i T_ispis).

Programi se pokreću redom, sa pauzom od 2 s između nivoa, da se svaki čvor registruje pre dece.
Redosled nije obavezan, jer se čvorovi sami ponovo povezuju, ali uređaji bez registrovanog
stabla dobijaju odbijanje `BEZ_RODITELJA`. Pre merenja u prozoru Izvora treba da se vide sva
četiri agregatora. Prozori ostaju otvoreni posle izlaza, da se vidi završni izveštaj. Gasi se
sa `q` u svakom prozoru, od listova ka Izvoru.

Proba (MinGW, 100 uređaja po 100 zahteva, 1–20 kW): 2.268 odobreno i 7.732 odbijeno, bez
izgubljenih i duplih, provera `DA`. Posle smirivanja Izvor prikazuje stanje u kom koren ima
U = H(Region 1) + H(Region 2), Region 2 ima U = H(Podregion), a svuda je R = W = 0 i nema
prekršaja (kriterijum T1). Stablo se sastavi i kada se programi pokrenu obrnutim redom.

## Pokretanje Potrošača

```
Potrosac.exe --agregator IP:PORT [--agregator2 IP:PORT] --prvi-id N [--uredjaja N] [--zahteva N]
             [--snaga KWmin-KWmax] [--zadrzavanje-ms N] [--rok-ms N] [--spor] [--spor-ms N]
             [--krugova N] [--pauza] [--csv PUTANJA]
```

Svaki uređaj je jedna nit (`Network/uredjaj.h`). Uređaji se prvo registruju, pa svi istovremeno
počinju da šalju zahteve. Uređaj čeka odgovor najviše rok + 300 ms, odobrenu snagu drži
`--zadrzavanje-ms`, pa je vraća sa RELEASE. Na REVOKE ili prekid veze odmah prestaje da je
koristi. Sve vreme čita poruke, osim u režimu `--spor`. Na kraju ispisuje ishode, gubitke,
duplikate i kašnjenje (p50, p95, p99, max), a uz `--csv` upisuje jedan red po zahtevu. Opcije su
opisane u `Potrosac.exe` bez argumenata.

Primer za stress test 1 (100 uređaja po 100 zahteva) i snimak UMDH posle svakog kruga:

```
Potrosac.exe --agregator 127.0.0.1:6002 --prvi-id 1000 --uredjaja 100 --zahteva 100 --snaga 1-20 --csv t1.csv
Potrosac.exe --agregator 127.0.0.1:6002 --prvi-id 1000 --uredjaja 100 --zahteva 100 --krugova 3 --pauza
```

Poslednji red izveštaja je provera. Ona daje `DA` samo ako se svaki uređaj registrovao i poslao
sve zahteve, ako svaki zahtev ima odgovor (odobreno + odbijeno = poslato) i ako nema izgubljenih
ni duplih odgovora. Zato krug u kom agregator nije radio ne prolazi. Izlazni kod je 0 kada su svi
krugovi prošli proveru, 1 pri grešci, 2 za pogrešne argumente, a 3 kada provera nije prošla ili
je test prekinut sa q ili Ctrl+C.

Spor klijent (T4-K1) šalje zahteve, a odgovore ne čita `--spor-ms` (podrazumevano 10 s).
Agregator treba da ga odvoji. Uređaj zato pre povezivanja postavlja prijemni bafer na 4 KB, jer
bi Windows inače sam povećavao bafer i u njega bi stale desetine hiljada odgovora. I sa malim
baferom kernel primi oko 5.000 odgovora, pa uređaj mora da pošalje više zahteva. Izmereno sa
obradom A5: sa 5.000 zahteva spor klijent nije odvojen, a sa 5.300, 6.000, 7.000 i 10.000 jeste,
i sa jednim i sa pet uređaja. Ispod 6.000 Potrošač ispisuje upozorenje. Uz `--spor` provera je da
je agregator prekinuo vezu svakom uređaju:

```
Potrosac.exe --agregator 127.0.0.1:6002 --prvi-id 9000 --zahteva 10000 --spor
```

## Stress test 2: program Putanje

Za svaki odobren zahtev utvrđuje ko ga je odobrio i posebno računa kašnjenje po ulaznom
agregatoru, grupi i dubini (p50, p95, p99, max). Ulaz su CSV Potrošača (`--csv`) i trag svakog
agregatora kroz koji zahtev prolazi (`Agregator.exe --trag`, upisuje se pri gašenju čvora).

```
Putanje.exe --koren ID --potrosac CSV [--potrosac CSV ...] --trag CSV [--trag CSV ...]
            [--izlaz CSV] [--zahtev UREDJAJ:REQ_ID] [--cilj lokalno|koren|izvor] [--najmanje N]
```

| Grupa | Značenje |
|-|-|
| `lokalno` | odobrio ulazni agregator iz svog H |
| `koren` | upit je stigao do korena, koren ga je odobrio iz svog H i zahtev je dobio baš tu snagu |
| `izvor` | isto, ali je i koren poslao upit Izvoru i dobio odobrenje |
| `medjucvor` | odobrio čvor između ulaznog i korena |
| `pokriven` | čekao je snagu iz ranijeg upita ili RELEASE-a, pa svoj upit nije poslat |
| `druga_snaga` | upit je poslat, ali je zahtev odobren iz druge snage (RELEASE ili odgovor na drugi upit) |
| `bez_putanje` | odobren, ali zapisi nedostaju ili se ne slažu |

Odbijeni, istekli, izgubljeni i prekinuti zahtevi se broje posebno i ne ulaze u kašnjenje. Svi
programi moraju da rade na istom računaru, jer se zapisi porede i po vremenu (`GetTickCount64`).

Trag čuva i `odgovor_req_id`: ID pozitivnog odgovora roditelja pri čijoj obradi je zahtev odobren,
ili 0 ako je snagu oslobodio drugi događaj. Za `medjucvor`, `koren` i `izvor` on na svakoj vezi mora
da bude jednak `up_req_id`. Inače zahtev nije čekao odgovor na svoj upit, pa ide u `druga_snaga`.
Tragovi bez te kolone se učitavaju uz upozorenje, a zahtevi sa upitom u njima su `bez_putanje`.

Isti zahtev Potrošača ne sme da se pojavi dvaput u ulaznim CSV-ovima, a izlazni fajl mora da bude
različit od svih ulaznih.

Uz `--cilj` izlazni kod je 3 ako neki ulazni agregator nema bar `--najmanje` uzoraka u toj grupi
ili ako nedostaje ulazni zapis nekog odobrenog zahteva, pa merenje treba ponoviti. Pod opterećenjem
su `pokriven` i `druga_snaga` očekivano velike grupe, jer zahtevi tada dele snagu iz ranijih upita i
RELEASE-a. Zato je za `koren` i `izvor` bolje manje uređaja sa više zahteva. `--zahtev` ispisuje trag jednog zahteva kroz sve nivoe:

```
Putanje.exe --koren 1 --potrosac potrosac.csv --trag trag_1.csv --trag trag_2.csv --trag trag_3.csv --trag trag_4.csv --cilj koren --najmanje 100
Putanje.exe --koren 1 --potrosac potrosac.csv --trag trag_1.csv --trag trag_2.csv --trag trag_3.csv --trag trag_4.csv --zahtev 1051:1
```

To su fajlovi koje `alati\stablo.bat` uz `TRAG=1` ostavlja u folderu `rezultati\`. Rezultati malih
scenarija (T4), poređenje dodela i primer traga su u [TESTIRANJE.md](TESTIRANJE.md).

## Build

**Visual Studio 2019** (toolset v142, x64): otvoriti `IKP_Tim23.sln` i izgraditi rešenje.
Potreban je **Windows 10 SDK** (Visual Studio Installer → Modify → Individual components).
Zajedničke postavke su u `zajednicko.props`: C++17, `/W4`, upozorenja kao greške, `ws2_32.lib`.
Izlaz je u `x64\Debug\` ili `x64\Release\`.

**Brza provera sa MinGW-om** (Git Bash, g++):

```bash
alati/build_mingw.sh          # gradi sve i pokreće sve testove
alati/build_mingw.sh Red_     # samo testovi čije ime počinje sa Red_
```

Skript koristi `-Wall -Wextra -Wpedantic -Wconversion -Werror`, pa hvata većinu onoga na šta
`/W4` upozorava. Novi `.cpp` fajl skript nađe sam, a u Visual Studio-u ga treba dodati u projekat.

## Pravila pisanja koda

- **C++17 bez STL-a.** Nema `std::vector`, `std::string`, `std::thread`, `std::mutex` i sl.
  Strukture podataka pišemo sami; dozvoljeni su C runtime (`string.h`, `stdio.h`, `stdlib.h`)
  i Windows API (niti, `CRITICAL_SECTION`, `CONDITION_VARIABLE`, WinSock2).
- **Odvojeni `.h` i `.cpp`.** Javni interfejs modula je u `.h`, svaka funkcija ima kratak
  komentar `///` (šta radi, šta vraća, ko sme da je zove).
- **Imena:** fajlovi `mala_slova.cpp`; tipovi `VelikoSlovo`; funkcije modula `Modul_Radnja`
  (`Red_Stavi`, `Protokol_Izvuci`); konstante u `namespace Konst`; enum-i su `enum class`.
- **`platforma.h` uvek prvi** među sistemskim zaglavljima (winsock2.h mora pre windows.h).
- **Snaga je u vatima** (`SnagaW`, `uint32_t`); zbirove računati u `uint64_t`. kW samo na ulazu i u ispisu.
- **Testovi:** svaka struktura i modul ima `Tests/test_<modul>.cpp`. Test se piše makroom
  `TEST(Modul_Opis)` i proverama `PROVERI`, `PROVERI_JEDNAKO`, a u pomoćnim nitima `PROVERI_NIT`
  (vidi `Tests/test_okvir.h`).

## Način rada

Grana po zadatku (npr. `k5-protokol`, `a1-hashmap`), pull request, pregled drugog člana pre
spajanja u `main`. Svaki PR ima test ili opis ponovljive provere i prolazi `alati/build_mingw.sh`.

## Dokumentacija

Objedinjena dokumentacija je `Dokumentacija/IKP_Projekat23_Dokumentacija.docx` (i `.pdf`), sa
poglavljima Uvod, Dizajn, Strukture podataka, Rezultati testiranja, Zaključak i Potencijalna
unapređenja. Izvor su Markdown fajlovi `Dokumentacija/1_uvod.md` do `6_potencijalna_unapredjenja.md`
i slike u `Dokumentacija/slike/` (`slike.py` crta SVG, koji se može otvoriti u Visio-u). Dokument
se pravi ponovo ovako:

```
cd Dokumentacija
npm install docx
node napravi_dokument.js
soffice --headless --convert-to pdf IKP_Projekat23_Dokumentacija.docx
```

Sirovi rezultati stress testa 1 i izveštaja T3 (CSV, brojači, UMDH snimci i razlike) su u
`Dokumentacija/rezultati/`, a skripte kojima su dobijeni u `alati/merenja/`.
