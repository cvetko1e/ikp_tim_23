# IKP – Projekat 23: Agregator / raspoređivač snage

Tim 23: Konstantin i Aleksa. Dizajn je u [DIZAJN.md](DIZAJN.md), a podela rada i faze M0–M4
su u dokumentu PODELA_RADA.

## Struktura

| Folder | Vrsta | Sadržaj |
|-|-|-|
| `Common/` | statička biblioteka | zajednički tipovi i konstante, konfiguracija, strukture podataka (kružni bafer, red, ...) |
| `Network/` | statička biblioteka | protokol (serijalizacija poruka), soketi i buđenje (K6), T_accept i T_io (K7), T_send (K8) |
| `Agregator/` | program | isti `.exe` za koren, region i podregion |
| `Izvor/` | program | Data destination, priključen na koren |
| `Potrosac/` | program | simulator uređaja (Data source) |
| `Tests/` | program | testovi svih struktura podataka i modula |
| `alati/` | skripte | `build_mingw.sh` za brzu proveru bez Visual Studio-a |

`Common` ne zavisi od `Network`. Programi i testovi zavise od obe biblioteke.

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
