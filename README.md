# IKP – Projekat 23: Agregator / raspoređivač snage

Tim 23: Konstantin i Aleksa. Dizajn je u [DIZAJN.md](DIZAJN.md), a podela rada i faze M0–M4
su u dokumentu PODELA_RADA.

## Struktura

| Folder | Vrsta | Sadržaj |
|-|-|-|
| `Common/` | statička biblioteka | zajednički tipovi i konstante, konfiguracija, strukture podataka (kružni bafer, red, ...), T_tajmer (K9) |
| `Network/` | statička biblioteka | protokol (serijalizacija poruka), soketi i buđenje (K6), T_accept i T_io (K7), T_send (K8), T_roditelj i životni ciklus čvora (K9), nit uređaja i izveštaj Potrošača (K10) |
| `Agregator/` | program | isti `.exe` za koren, region i podregion |
| `Izvor/` | program | Data destination, priključen na koren |
| `Potrosac/` | program | simulator uređaja (Data source) |
| `Tests/` | program | testovi svih struktura podataka i modula |
| `alati/` | skripte | `build_mingw.sh` za brzu proveru bez Visual Studio-a |

`Common` ne zavisi od `Network`. Programi i testovi zavise od obe biblioteke.

## Pokretanje Agregatora

```
Agregator.exe --id N --port P --budzet KW --roditelj IP:PORT [--prag-viska PROCENAT]
```

Agregator se povezuje sa roditeljem (drugi Agregator ili Izvor) i ponavlja pokušaj svake 1 s.
Posle prekida veze se sam ponovo poveže. Gasi se tasterom `q` ili sa Ctrl+C (uredno gašenje,
DIZAJN.md). Dok Aleksina obrada (A4, A5) ne stigne, Agregator koristi privremenu obradu
(`Network/privremena_obrada.h`): registruje decu i roditelja, ali ne raspoređuje snagu.

Primer sa dva agregatora na jednom računaru (koren nema Izvor, pa samo pokušava da se poveže):

```
Agregator.exe --id 1 --port 6001 --budzet 100 --roditelj 127.0.0.1:6000
Agregator.exe --id 2 --port 6002 --budzet 50 --roditelj 127.0.0.1:6001
```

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
