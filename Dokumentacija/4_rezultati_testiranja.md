# 4. Rezultati testiranja

## 4.1. Uslovi

Merenja T1, T3 i T4-K urađena su na računaru sa procesorom AMD Ryzen 7 5700X3D (8 jezgara, 16
logičkih procesora), 24 GB memorije i Windows 10 IoT Enterprise LTSC (19044), sa programima
prevedenim MinGW g++ 15.2 (`-O1`), na kodu iz `main` (`faaaf89`) uz ispis broja pokušaja
povezivanja u Agregatoru (grana `t4-k`). Svi programi su na istom računaru i razgovaraju preko
127.0.0.1. Aleksina merenja (T4-A, T2) urađena su na drugom računaru, sa Visual Studio 2019 v142
Release x64 (vidi `TESTIRANJE.md`).

Programe su pokretale, gasile sa `q` i Ctrl+C i merile skripte iz `alati/merenja/`
(`t1.py`, `t3.py`, `t4k.py`), koje se mogu ponovo pokrenuti. Brojači sistema su iz
PerfMon-a (`typeperf`, jednom u sekundi), a brojači procesa za Potrošač, koji se pokreće tek sa
opterećenjem, iz Windows API-ja na svakih 250 ms. Sirovi rezultati su u
`Dokumentacija/rezultati/`: za T1 provere, brojači, uzorci procesa i logovi svakog pokretanja, a
CSV Potrošača (jedan red po zahtevu) spakovani u `T1/potrosac_csv.zip`; za T3 razlike UMDH
snimaka i brojači.

## 4.2. Jedinični testovi

`Tests.exe` ima 303 testa i svi prolaze (MinGW na ovom računaru i Visual Studio 2019 kod Alekse).

| Deo | Testova | Autor |
|-|-|-|
| strukture mrežnog dela: kružni bafer, red, red novih soketa, bafer bajtova, mapa veza, statistika | 42 | Konstantin |
| protokol, soketi, konfiguracija, T_accept i T_io, T_send, T_roditelj, T_tajmer, čvor, uređaj, izveštaj | 104 | Konstantin |
| hash mapa, lista, karantin, stablo, stanje Izvora | 57 | Aleksa |
| obrada, prekidi, Izvor, Putanje | 100 | Aleksa |

Testovi sa soketima rade na lokalnim portovima koje bira sistem, pa se mogu pokretati
istovremeno. Testovi niti T_roditelj i uređaja provereni su i pod opterećenjem procesora (16
zauzetih procesa), bez ijednog pada.

## 4.3. Stress test 1: budžet pod opterećenjem (T1)

**Postavka.** Celo stablo iz primera (Izvor 1000 kW, koren 600, Region 1 250, Region 2 300 i
Podregion 25 kW) i jedan Potrošač sa 100 uređaja po 100 zahteva: prva polovina uređaja na
Regionu 1, druga na Podregionu, svi sa zajedničkog početnog event-a. Snaga zahteva je slučajna od
1 do 30 kW, a odobrena snaga se drži 50 ms. Budžet Podregiona je namerno mali, pa svaki zahtev
preko 25 kW mora biti odbijen, a istovremeni zahtevi na obe grane premašuju raspoloživo.
Test je ponovljen po tri puta sa pragom viška 30% i 0%.

**Kriterijumi** (PODELA_RADA, T1): svih 10.000 parova (uređaj, req_id) ima tačno jedan konačan
odgovor; odobreno + odbijeno = 10.000 i oba su veća od 0; zahtev preko budžeta ulaznog
agregatora je odbijen; nijedan čvor nema prekršaj budžeta tokom celog testa; posle povrata
snage i smirivanja na svakom agregatoru važi R = W = 0, U je jednako zbiru H njegovih
podređenih agregatora, `H − U` nije veće od praga viška, a dodela Izvora korenu jednaka je H
korena. Uz prag 0 sav višak mora da se vrati Izvoru.

| Prag | Pokretanje | Odobreno | Odbijeno | Preko B odbijeno | p50 / p99 odgovora | Završno stanje (H korena, dodela Izvora) | Ishod |
|-|-|-|-|-|-|-|-|
| 30% | 1 | 1.267 | 8.733 | 900 od 900 | 0,50 / 1,14 ms | 162,385 kW = 162,385 kW | prolazi |
| 30% | 2 | 1.058 | 8.942 | 900 od 900 | 0,50 / 1,01 ms | 24,858 kW = 24,858 kW | prolazi |
| 30% | 3 | 1.035 | 8.965 | 900 od 900 | 0,57 / 1,08 ms | 194,989 kW = 194,989 kW | prolazi |
| 0% | 1 | 1.317 | 8.683 | 900 od 900 | 0,60 / 1,08 ms | 0 = 0 | prolazi |
| 0% | 2 | 1.128 | 8.872 | 900 od 900 | 0,57 / 1,26 ms | 0 = 0 | prolazi |
| 0% | 3 | 1.036 | 8.964 | 900 od 900 | 0,53 / 1,08 ms | 0 = 0 | prolazi |

U svih šest pokretanja: 10.000 jedinstvenih parova, svaki sa jednim odgovorom, bez izgubljenih i
duplih; svi odbijeni zahtevi imaju razlog BUDZET; na sva četiri agregatora „Prekršaja: 0,
invarijante važe“; Potrošač vraća izlazni kod 0. Budžet je proveren i sa strane uređaja, iz
CSV-a Potrošača: najveća istovremena potrošnja (od prijema odobrenja do RELEASE) kroz svih šest
pokretanja je 249,99 od 250 kW na Regionu 1 i 24,99 od 25 kW na Podregionu; isti rezultat je
dobila i Aleksa svojom skriptom. Primer završnog stanja (prag 30%, prvo pokretanje), iz prikaza
Izvora:

| Čvor | B | H | U | R | W | Zbir H dece |
|-|-|-|-|-|-|-|
| koren | 600 | 162,385 | 96,254 | 0 | 0 | 71,260 + 24,994 = 96,254 |
| Region 1 | 250 | 71,260 | 0 | 0 | 0 | 0 |
| Region 2 | 300 | 24,994 | 4,498 | 0 | 0 | 4,498 |
| Podregion | 25 | 4,498 | 0 | 0 | 0 | 0 |

Faza zahteva traje 6,3–6,4 s (oko 1.580 odgovora u sekundi), jer svaki odobren zahtev drži snagu
50 ms. **Resursi** (najveća vrednost tokom testa, opseg kroz šest pokretanja):

| Brojač | Vrednost |
|-|-|
| CPU, ceo računar (`Processor(_Total)\% Processor Time`) | 7,6–18,9% |
| Context switch-eva u sekundi (`System\Context Switches/sec`) | 54.600–88.600 |
| Mrežno opterećenje (`TCPv4\Segments/sec`, saobraćaj preko 127.0.0.1) | 53.800–57.200 segmenata/s |
| Potrošač: CPU / privatna memorija / handle-ovi | 6,5–10,8% svih jezgara / 3,2–3,6 MB / 228–276 |
| Potrošač: niti | 101 na početku; opadaju kako uređaji završavaju svoje zahteve |
| Region 1 i Podregion: CPU / privatna memorija / niti / handle-ovi | 3,2–7,1% / 1,38–1,47 MB / 10 / 80–97 |
| Koren: CPU / privatna memorija / niti / handle-ovi | ≤ 0,7% / 1,07 MB / 10 / 78 |
| Izvor: CPU / privatna memorija / niti / handle-ovi | 0,4% / 0,98 MB / 5 / 59 |

Ulazni agregatori (Region 1 i Podregion) nose skoro sav saobraćaj, a koren i Izvor vide samo
upite za deficit. Memorija i broj handle-ova agregatora ne rastu tokom testa.

## 4.4. Stress test 2: vreme odobravanja do korena (T2, Aleksa)

<!-- github -->
Tekst se uključuje iz `dokumentacija-aleksa/D4.md`, odeljak 9.
<!-- /github -->
Detaljne tabele po grupama i dubini su u `TESTIRANJE.md`, odeljak „Stress test 2“.

<!-- ukljuci: ../dokumentacija-aleksa/D4.md | od=## 9. | do=## 10. | bez_naslova -->

## 4.5. Curenje memorije i handle-ova (T3)

**Postupak.** Za UMDH je programima uključena baza stekova alokacija (`gflags /i <program> +ust`),
a posle merenja isključena. Za svaki program napravljena su dva snimka **istog živog procesa** u
uporedivoj fazi: posle jednog normalnog kruga zahteva i 3,5 s mirovanja (snimak „pre“), pa posle
tri ciklusa opterećenja i istog normalnog kruga (snimak „posle“). Jedan ciklus:

- **Izvor i Region 1:** Potrošač sa 100 uređaja nasilno ugašen usred slanja, pad i ponovno
  pokretanje korena (Izvor vidi prekid i povratak korena, a Region 1 gubi i ponovo dobija
  roditelja), pa normalan krug od 10.000 zahteva;
- **koren:** Potrošač nasilno ugašen, pad i povratak Regiona 2 (dete) i Izvora (roditelj), pa
  normalan krug;
- **Potrošač:** `--krugova 4 --pauza`, snimci posle prvog i posle četvrtog kruga, a u trećem
  krugu pada i vraća se Region 2, pa uređaji na Podregionu dobijaju REVOKE.

Razlika snimaka je `umdh pre posle`. Adrese iz izvršnih fajlova prevedene su na funkcije sa
`addr2line`, jer MinGW ne pravi PDB. U repozitorijumu su razlike; sami snimci nisu, jer sadrže
lokalne putanje računara.

| Program | Promena heap-a (UMDH) | Handle Count | Thread Count | Objašnjenje |
|-|-|-|-|-|
| Izvor | −2.272 B | 59 → 59 | 5 → 3 | nijedna nova alokacija |
| Agregator, Region 1 | −5.744 B | 76 → 76 | 10 → 8 | jedina dva nova bloka od 1 KB su nizovi zapisa veza u T_send (`ProsiriNizove`, `slanje.cpp:63–64`), udvostručeni sa 64 na 128 mesta; stari nizovi su oslobođeni |
| Agregator, koren | −2.656 B | 78 → 78 | 10 → 8 | nijedna nova alokacija |
| Potrošač | +7.616 B | 55 → 55 | 4 → 4 | ceo porast je u WinSock-u (`WS2_32!WahInsertHandleContext` iz `socket()`), tabela konteksta handle-ova koju oslobađa `WSACleanup` |

Za Izvor, koren i Region 1 heap posle opterećenja je manji nego pre, a broj handle-ova je
isti. Kod Regiona 1 nizovi zapisa veza u T_send rastu do najvećeg broja različitih vrednosti
soketa koje je veza imala (posle ponovnih povezivanja 50 uređaja ih je bilo više od 64) i dalje
ne rastu, jer Windows ponovo koristi vrednosti zatvorenih soketa. Kod Potrošača porast od 7,6 KB
je u WinSock-ovoj tabeli handle-ova, ne u kodu projekta. Broj niti posle je manji nego pre,
jer su u prvom snimku postojale i privremene radne niti Windows-a; Izvor posle ima tačno svoje
tri niti (glavna, T_prijem, T_ispis).

**Performance counter-i bez baze stekova.** Ista tri postupka ponovljena su bez `+ust` (baza
stekova sama troši memoriju), sa pet ciklusa (Potrošač sa šest krugova):

| Program | Privatna memorija pre → posle | Handle Count | Thread Count |
|-|-|-|-|
| Izvor | 966.656 → 909.312 B | 59 → 59 | 5 → 3 |
| Agregator, Region 1 | 1.372.160 → 1.355.776 B | 76 → 76 | 10 → 8 |
| Agregator, koren | 1.081.344 → 1.024.000 B | 78 → 78 | 10 → 8 |
| Potrošač (posle 1. i 6. kruga) | 2.314.240 → 1.421.312 B | 55 → 55 | 4 → 4 |
| Izvor, ponovila Aleksa sa v142 Release | 1.024.000 → 937.984 B | 59 → 59 | 6 → 3 |

Ni u jednom programu privatna memorija, broj handle-ova ni broj niti ne rastu posle ponovljenog
opterećenja, prekida i ponovnog povezivanja.

Aleksa je proveru za Izvor ponovila sa v142 Release (poslednji red tabele), a test
`Izvor_BezCurenjaHandleova` uz to 30 puta zaredom pokreće i gasi Izvor sa korenom i poredi broj
handle-ova.

**Izlaz niti i procesa.** Posle svakog merenja svi programi su ugašeni sa `q` i izašli su sami,
sa izlaznim kodom 0, bez preostalih procesa. Vremena gašenja pod opterećenjem su u T4-K3.

## 4.6. Mali scenariji (T4)

Ulazi, očekivani i stvarni ishodi svih malih scenarija su u `TESTIRANJE.md`, a delovi koji traže
tačan redosled poruka proveravaju se testovima bez soketa, navedenim uz svaki scenario.

| Oznaka | Scenario | Ko | Ishod |
|-|-|-|-|
| T4-A1 | lokalno odobrenje, deficit, zahtev preko B, FIFO | Aleksa | prolazi |
| T4-A2 | dupli RELEASE, vraćanje viška do Izvora, prekid bez RELEASE | Aleksa | prolazi |
| T4-A3 | kašnjenje Izvora, rok po dubini na 4 nivoa | Aleksa | prolazi |
| T4-A4 | STATUS deteta pre roditelja, prekid i povratak grane | Aleksa | prolazi |
| T4-A5 | REVOKE podređenom agregatoru dok su njegove poruke na putu | Aleksa | prolazi |
| T4-Z | preklapanje odobrenja pri urednom gašenju i padu procesa | obojica | prolazi: snaga ponovo raspoloživa posle 2,00–2,14 s, bez preklapanja |
| T4-Z | opoziv odložen preko 2 s (uređaj ne čita poruke) | Aleksa | izmereno: preklapanje traje koliko opoziv kasni, umanjeno za 2 s (0, 2,5 i 7,5 s za kašnjenja 0,5, 4,5 i 9,5 s); poznato ograničenje iz dizajna |
| T4-K1 | 100 veza i spor klijent | Konstantin | prolazi |
| T4-K2 | dupli ID, poruka pre potvrde, ponovna veza i stari događaj | Konstantin | prolazi |
| T4-K3 | pun red, prekid tokom slanja, nedostupan roditelj, `q` i Ctrl+C | Konstantin | prolazi |
