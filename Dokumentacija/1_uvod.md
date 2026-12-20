# 1. Uvod

## 1.1. Cilj projekta

Zadatak (projekat 23, „Agregator – raspoređivač snage“) je sistem koji raspoređuje električnu
snagu u mreži podeljenoj na delove. Svaki deo mreže vodi jedan **agregator** sa budžetom snage u
kW. Na agregator se kače **uređaji** (Data source), koji traže snagu za svoj rad i javljaju kada
je više ne koriste, i **podređeni agregatori**, koji vode manje delove mreže. Agregator odobrava
zahtev ako ima dovoljno slobodne snage. Ako nema, traži razliku od nadređenog agregatora i čeka
odgovor, a uređaj za to vreme čeka. Na centralni agregator (koren) priključena je aplikacija
**Izvor** (Data destination), koja odobrava snagu korenu i ispisuje stanje celog stabla.

Osnovni zahtev je da **zbir odobrene snage u delu mreže nikada ne pređe budžet tog dela**, ni
kada mnogo uređaja traži snagu istovremeno. Sistem treba testirati na malom i velikom broju
zahteva (oko 10.000) i dokumentovati testiranje. Predloženi stress testovi su 10.000 zahteva
iz 100 uređaja istovremeno, uz proveru da budžet nijednom nije prekoračen, i vreme odobravanja
kada zahtev mora do korena.

Opšti zahtevi predmeta su ispoštovani ovako:

| Zahtev | Kako je rešen |
|-|-|
| C/C++ na Windows-u, Visual Studio, WinSock2 | C++17 bez STL-a, Visual Studio 2019 (v142), WinSock2 i TCP preko 127.0.0.1 |
| Procesi komuniciraju preko soketa | Izvor, Agregator i Potrošač su posebni procesi, a poruke idu binarnim protokolom preko TCP-a |
| Samostalne strukture podataka sa testovima | kružni baferi, redovi, hash mapa, lista, karantin i stablo napisani su bez STL-a, a svaka struktura ima svoje testove (303 testa ukupno) |
| Dva stress testa uz praćenje resursa | T1 (budžet pod opterećenjem) i T2 (vreme odobravanja), uz CPU, memoriju, mrežno opterećenje, broj niti i context switch-eve |
| Uredno gašenje bez curenja | sve niti se završavaju same na `q` ili Ctrl+C; curenje je provereno alatom UMDH i performance counter-ima (T3) |
| Kod u .h i .cpp, dokumentovane metode, zajednički kod u bibliotekama | dve statičke biblioteke, Common i Network, a svaka javna funkcija je opisana u zaglavlju |

## 1.2. Komponente sistema

Sistem čine tri konzolne aplikacije, dve biblioteke, program sa testovima i pomoćni alati.

| Komponenta | Vrsta | Uloga |
|-|-|-|
| **Agregator.exe** | program | isti izvršni fajl za koren, region i podregion; uloga i položaj u stablu zadaju se argumentima (`--id`, `--port`, `--budzet`, `--roditelj`) |
| **Izvor.exe** | program | Data destination: odobrava snagu korenu iz svoje ukupne snage i jednom u sekundi ispisuje stanje celog stabla iz STATUS poruka |
| **Potrošač.exe** | program | simulator uređaja (Data source): jedna nit po uređaju, zajednički početak svih niti, merenje kašnjenja, izveštaj i CSV |
| **Common** | statička biblioteka | zajednički tipovi i konstante, konfiguracija, strukture podataka, pravila budžeta agregatora (T_obrada) i T_tajmer |
| **Network** | statička biblioteka | protokol, soketi, mrežne niti agregatora (T_accept, T_io, T_send, T_roditelj), životni ciklus čvora, Izvor, nit uređaja i izveštaj Potrošača |
| **Tests.exe** | program | 303 automatska testa svih struktura i modula, bez spoljnih biblioteka |
| **Putanje.exe** | alat | za stress test 2 spaja CSV Potrošača sa tragovima agregatora i svrstava odobrene zahteve po putanji |
| `alati\stablo.bat` | skripta | pokreće celo stablo iz primera, svaki program u svom prozoru |

Podređeni agregator se na roditelja povezuje isto kao uređaj i koristi iste poruke, pa je za
roditelja on samo još jedan klijent. Zato isti `Agregator.exe` radi na svakom nivou stabla, a
dubina stabla nije ograničena kodom, nego rokom zahteva (oko 15 nivoa sa rokom od 5 s).

## 1.3. Primer stabla

Specifikacija zadatka kao arhitekturu servisa daje stablo: Izvor, ispod njega koren (država),
ispod korena Region 1 i Region 2, ispod Regiona 2 Podregion, a potrošači su na Regionu 1 i na
Podregionu. Isto stablo pokreće skripta `alati\stablo.bat`, sa ID-jevima, portovima i budžetima
sa slike.

![Primer stabla iz specifikacije, kako ga pokreće alati\stablo.bat](slike/stablo.png)

Izvor ima ID 0, agregatori ID-jeve od 1 do 999, a uređaji od 1000 naviše, u nepreklapajućim
opsezima po granama. Budžeti su izabrani samo za primer: svaki deo mreže ima budžet nezavisno od
dece (koren 600 kW, a regioni zajedno 550 kW), a pravila budžeta garantuju da zbir odobrenog u
podstablu nikad ne pređe budžet čvora iznad njega, ni kada je zbir budžeta dece veći.

## 1.4. Organizacija rada i dokumenta

Projekat su radili Konstantin i Aleksa, po podeli rada iz dokumenta PODELA_RADA. Granica rada su
ulazni i izlazni red agregatora:

- **Konstantin:** Visual Studio rešenje, zajednički tipovi, redovi i baferi, protokol, soketi,
  mrežne niti agregatora (T_accept, T_io, T_send, T_roditelj, T_tajmer), glavna nit i
  integracija, Potrošač, skripte i merenje resursa (stress test 1 i izveštaj T3).
- **Aleksa:** hash mapa, lista, karantin i stablo, T_obrada sa pravilima budžeta, rokovima i
  prekidima, kompletan Izvor i alat Putanje (stress test 2).

Svaka izmena je išla kroz posebnu granu i pregled drugog člana pre spajanja. U radu su korišćeni
i AI asistenti (Claude i Codex) za pisanje i pregled koda; svaki takav doprinos naveden je u
porukama commit-ova i opisima pull request-ova.

Dokument ima šest poglavlja: Uvod, Dizajn (dijagram komponenti i obrazloženje), Strukture
podataka, Rezultati testiranja, Zaključak i Potencijalna unapređenja. Detaljna pravila i
rezultati su i u repozitorijumu: `DIZAJN.md` (dizajn), `TESTIRANJE.md` (mali scenariji) i
`README.md` (pokretanje i build).
