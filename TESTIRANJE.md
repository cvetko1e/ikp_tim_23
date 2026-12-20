# Testiranje sa pravim programima

Rezultati malih scenarija T4, poređenje dodela, trag jednog zahteva i stress test 2. Scenariji i
očekivani ishodi su iz dokumenta PODELA_RADA, odeljak 6. Stress test 1 i UMDH nisu ovde.

## Uslovi

- **Kod:** A7 sa kolonom `odgovor_req_id` u tragu, spojen sa K11 (`b550aa2`), v142 Release x64.
- **Računar:** Intel Core i5-10400F (12 logičkih procesora), 16 GB, Windows 10 Home (19045). Svi programi su na istom računaru, preko 127.0.0.1.
- **Ponavljanja:** svaki urađen scenario T4 je pokrenut tri puta, sa istim ishodom. Za vremena je
  naveden opseg iz sva tri pokretanja. Merenje sa 10.000 zahteva je pokrenuto jednom.
- **Vremena** su iz CSV-a Potrošača i tragova (`GetTickCount64`, korak oko 16 ms), a stanje je iz
  prikaza Izvora, koji se osvežava jednom u sekundi.
- **T4-K** (Konstantin) je meren na drugom računaru i sa drugim prevodiocem: `main` (`faaaf89`) uz
  ispis broja pokušaja povezivanja u Agregatoru, MinGW g++ 15.2 (`-O1`), AMD Ryzen 7 5700X3D
  (16 logičkih procesora), 24 GB, Windows 10 IoT Enterprise LTSC (19044). I ovde je svaki
  scenario pokrenut tri puta, sa istim ishodom, i naveden je opseg. Vreme gašenja je od slanja
  `q` ili Ctrl+C u konzolu programa do izlaska procesa, a meri ga skripta
  `alati/merenja/t4k.py`.

ID-jevi: 1 je koren, 2 Region 1, 3 Region 2, 4 Podregion (ispod Regiona 2). Uređaji su od 1000.

## T4: mali scenariji

| Oznaka | Ulaz | Očekivano | Stvarno | Status |
|-|-|-|-|-|
| T4-A1 | Izvor → 1 → 2, B = 100 kW, prag 100%. Dva zahteva od po 60 kW istovremeno | jedan odobren, drugi `BUDZET` | jedan `OK`, drugi `BUDZET` | prolazi |
| T4-A1 | zatim 40 kW, a H = 60, U = 0 | lokalno odobrenje, bez upita | `OK`, `up_req_id` = 0 | prolazi |
| T4-A1 | zatim 80 kW, a H = 60, U = 0 | naviše ide samo deficit od 20 kW | `OK`, u tragu korena je upit od 20 kW | prolazi |
| T4-A1 | zatim 120 kW, više od B | `BUDZET`, bez upita | `BUDZET`, `up_req_id` = 0 | prolazi |
| T4-A2 | Izvor → 1 → 2, prag 0. Uređaj drži 50 kW, pa šalje RELEASE | dodela na Izvoru 50, pa 0 | 50,000, pa 0,000 kW | prolazi |
| T4-A2 | Uređaj drži 100 kW = B, a Potrošač se nasilno ugasi | snaga ostaje u U, pa je drugi dobija tek posle 2 s | do tada `BUDZET`, ponovo odobrena posle 2,02–2,05 s | prolazi |
| T4-A3 | Izvor → 1 → 2 → 3 → 4, svaki ispod prethodnog. Izvor kasni 6 s, rok uređaja je 5 s | odbijanje posle oko 4,1 s, pre roka na svakom nivou | 4,19 s; koren `ROK`, ostali i uređaj `ODOZGO` | prolazi |
| T4-A3 | isti zahtev, odobrenje Izvora stiže posle isteka | snaga se vraća, H se ne uvećava | dodela na Izvoru 50, pa 0 kW; jedan istekao upit | prolazi |
| T4-A4 | Celo stablo, Region 2 se nasilno ugasi, pa ponovo pokrene | Region 2 i Podregion su nedostupni, pa se vraćaju bez duplikata | oznaka `NEDOSTUPAN` na oba, posle povratka svaki čvor tačno jednom | prolazi |
| T4-A5 | 40 uređaja na obe grane, Izvor se nasilno ugasi usred rada i pokrene ponovo | stare poruke ne menjaju stanje, H deteta je jednako dodeli | 0 prekršaja, 0 grešaka protokola, dodele jednake na svim vezama | prolazi |
| T4-Z | Region 1 drži svih 100 kW korena i **uredno** se ugasi, a Region 2 traži 100 kW | nema preklapanja | Region 2 dobija snagu 2,02–2,03 s pošto je uređaj prestao da je koristi | prolazi |
| T4-Z | isto, ali se Region 1 **nasilno** ugasi | nema preklapanja | 2,03–2,06 s | prolazi |
| T4-Z | isto, ali uređaj na Regionu 1 ne čita poruke, pa opoziv vidi tek posle 0,5, 4,5 i 9,5 s | preklapanje postoji kada opoziv kasni više od 2 s (poznato ograničenje) | preklapanja nema, pa 2,5 s, pa 7,5 s (vidi Odložen opoziv) | izmereno |
| T4-K1 | Izvor → 1 → 2, B Regiona 20.000 kW. Na Regionu 100 uređaja po 100 zahteva od 1 do 20 kW | svi odgovori stižu | 10.000 od 10.000, p99 2,91–3,37 ms | prolazi |
| T4-K1 | isto, dok na istom Regionu spor klijent (`--spor`, 10.000 zahteva) ne čita odgovore | ostali napreduju, spor klijent se odvaja (bafer preko 64 KB ili 5 s bez pražnjenja) | ostalih 100 uređaja: 10.000 od 10.000, p99 3,21–3,35 ms. Spor klijent je odvojen u sva tri pokretanja (`sporih klijenata 1`) | prolazi |
| T4-K2 | Drugi agregator sa ID-jem 2 ispod korena dok pravi agregator 2 radi, 7 s | `DUPLI_ID` samo za novu vezu, pravi agregator 2 radi dalje, bez povezivanja u krug | 4 odbijene registracije za 7 s, novi pokušaj oko 2 s posle prekida. Uređaji na pravom agregatoru 2: 1.000 od 1.000 odobreno | prolazi |
| T4-K2 | Drugi Potrošač sa istim ID-jem uređaja (1500) dok prvi radi | drugi ne dobija ništa dok prvi ne ode | 3 odbijene registracije. Prvi zahtev drugog poslat je 1,88–1,95 s posle kraja prvog, a zatim je 5 od 5 odobreno | prolazi |
| T4-K2 | Sirov TCP klijent šalje POWER_REQ pre REGISTER, pa REGISTER i isti zahtev | bez odgovora i bez dodele, pa uredna obrada | bez odgovora, veza ostaje otvorena, Region beleži 1 grešku protokola. Posle `REGISTER_ACK` isti `req_id` 1 je odobren | prolazi |
| T4-K2 | 50 uređaja radi na Regionu, koren se nasilno ugasi i posle 0,5 s ponovo pokrene | REVOKE uređajima, `BEZ_RODITELJA` dok nema veze, nova veza tek posle 2 s | Region se ponovo povezao posle 2,05–2,09 s. Svih 50 uređaja je dobilo REVOKE. Svih 20.000 zahteva ima odgovor: 2.898–2.997 odobreno, ostali `BEZ_RODITELJA`, jer su ih uređaji potrošili dok koren nije radio. 0 prekršaja | prolazi |
| T4-K3 | Agregator čiji roditelj ne radi, 5 s, pa `q` | ponavlja pokušaj (pauza 1 s posle neuspeha), gasi se odmah | 3 pokušaja za 5 s (connect ka zatvorenom portu traje do 1 s, pa pauza 1 s), gašenje 84–117 ms | prolazi |
| T4-K3 | Potrošač (10 uređaja) bez agregatora, Ctrl+C posle 3 s | izlazi odmah | 126–128 ms, izlazni kod 3 | prolazi |
| T4-K3 | Potrošač sa 100 uređaja se nasilno ugasi usred slanja | Region radi dalje, snaga ostaje u karantinu 2 s | U Regiona 1.031–1.075 kW, pa U = 0 na prikazu Izvora 2,97–3,04 s posle gašenja (karantin 2 s, STATUS i prikaz jednom u sekundi) | prolazi |
| T4-K3 | Pod opterećenjem (100 uređaja po 2.000 zahteva) `q` i Ctrl+C Potrošaču | izlazi, bez zaglavljenih niti | Ctrl+C 125–128 ms, `q` 44–155 ms, krug označen kao prekinut, izlazni kod 3 | prolazi |
| T4-K3 | Isto opterećenje, `q` ili Ctrl+C Izvoru | izlazi, koren i Region nastavljaju | Ctrl+C 126–142 ms, `q` 189 ms, izlazni kod 0. Uređaji dobijaju REVOKE i dalje odgovore (`BEZ_RODITELJA`, `ODOZGO`), bez izgubljenih | prolazi |
| T4-K3 | Isto opterećenje, `q` ili Ctrl+C Regionu | izlazi, bez prekršaja | `q` 84–128 ms, Ctrl+C 126 ms, izlazni kod 0, 0 prekršaja. Uređaji odustaju posle 10 pokušaja povezivanja (20,7–20,8 s), izlazni kod 3 | prolazi |
| T4-K3 | Koren bez roditelja i dece, `q` ili Ctrl+C | izlazi | 136–933 ms: do 1 s kada je u toku connect ka Izvoru koji ne radi | prolazi |

Delovi koji zahtevaju tačan redosled poruka ne mogu pouzdano da se izazovu preko mreže, pa ih
dokazuju testovi bez soketa:

| Oznaka | Šta | Test |
|-|-|-|
| T4-A1 | FIFO i odbijanje sa kraja liste | `Obrada_FifoBezPreskakanja`, `Obrada_OdbijanjeSaKraja` |
| T4-A2 | dupli RELEASE uređaja | `Obrada_ReleaseUredjaja` |
| T4-A3 | odgovor između dva TICK-a posle isteka | `Prekidi_OdgovorIzmedjuTickova` |
| T4-A4 | STATUS deteta pre roditelja | `Stablo_DetePreRoditelja` |
| T4-A5 | upit i RELEASE(0, x) sa opozvane veze | `Prekidi_OpozvanoDete` |
| T4-K1 | više od 64 veze sa neposlatim podacima u isto vreme | `Slanje_ViseOd64VezaSaZaostatkom`, `Mreza_StoVezaPrivremenaObrada` |
| T4-K1 | spor klijent po veličini bafera i po vremenu | `Slanje_SporKlijentPrekoMaxBafera`, `Slanje_SporKlijentPoVremenu`, `Slanje_MrezaPrijavljujePrekidSporeVeze` |
| T4-K2 | poruka posle odbijenog REGISTER-a i zahtev sa stare veze na istom soketu | `Obrada_OdbijenaVezaOstajeIskljucena`, `Obrada_ZahtevNeregistrovaneVeze` |
| T4-K2 | stari događaj: odgovor ili PARENT_DOWN stare veze ne menja novu | `Obrada_OdgovorStareVeze`, `Slanje_ZatvorenaVezaPamtiBroj`, `Roditelj_PogresanBroj`, `Uredjaj_OdgovorPrePotvrdeNoveVezeJeNepoznat` |
| T4-K2 | razmak od 1 s između dva pokušaja povezivanja | `Roditelj_RazmakIzmedjuPokusaja`, `Roditelj_GasenjeTokomRazmaka` |
| T4-K3 | pun red: proizvođač čeka, SHUTDOWN i na punom redu | `Red_ZavrsiUlazNaPunomRedu`, `Red_UzimanjeBudiProizvodjaca`, `Red_ZatvaranjeBudiProizvodjaca`, `Mreza_ZatvorenUlazniRedZadrzavaSokete` |
| T4-K3 | gašenje sa neposlatim podacima i bez roditelja; dvostruko zatvaranje | `Slanje_GasenjeRokIstice`, `Slanje_ZatvoriBezBaferaIPogresanBroj`, `Cvor_GasenjeDokRoditeljNijeDostupan`, `Mreza_GasenjeSaAktivnimVezama`, `Soket_ZatvoriDvaput` |

Pun red i dvostruko zatvaranje se sa pravim programima ne vide spolja. U svim pokretanjima T4-K
svaki proces je izašao sam, sa očekivanim izlaznim kodom (0, odnosno 3 za Potrošač čiji test nije
završen), bez pada i bez preostalih procesa.

## Odložen opoziv (T4-Z)

Karantin od 2 s pretpostavlja da uređaji redovno čitaju poruke (DIZAJN, Prekid veze, Ograničenje).
Ovde je ta pretpostavka namerno prekršena, da se izmeri koliko traje preklapanje.

**Tok:** koren ima 100 kW. Uređaj A na Regionu 1 dobije svih 100 kW i prestane da čita (`--spor`).
Region 1 se zatim ugasi, a uređaj B na Regionu 2 stalno traži 100 kW. Vremena su od gašenja Regiona 1,
opseg iz tri pokretanja:

| Region 1 ugašen | A prestaje da koristi snagu | B dobija snagu | Obojica je koriste |
|-|-|-|-|
| uredno | 0,52–0,53 s | 2,11–2,14 s | 0 |
| uredno | 4,52–4,53 s | 2,00–2,03 s | 2,50–2,52 s |
| uredno | 9,53–9,55 s | 2,00–2,03 s | 7,52–7,53 s |
| nasilno | 0,53–0,55 s | 2,03–2,08 s | 0 |
| nasilno | 4,53 s | 2,00–2,05 s | 2,48–2,53 s |
| nasilno | 9,53 s | 2,00–2,13 s | 7,41–7,53 s |

- **Preklapanje traje koliko opoziv kasni, umanjeno za 2 s.** Dok kasni manje od 2 s, preklapanja
  nema. Gornje granice nema: zavisi samo od toga kada uređaj ponovo počne da čita.
- **Na osnovu čega je snaga ponovo dodeljena:** samo na osnovu isteka karantina. U tragu korena su svi
  raniji zahtevi Regiona 2 odbijeni sa `BUDZET` (214 u 18 pokretanja), a nijedan nije odobren pre
  2,00 s posle prekida.
- **Koren to ne može da primeti.** Njegova evidencija je sve vreme ispravna i prijavljuje 0 prekršaja.
  Preklapanje se vidi samo poređenjem CSV-ova oba uređaja (`odgovor_ms` i `kraj_ms`).

Tokom preklapanja su uređaji zajedno koristili 200 kW uz budžet od 100 kW.
Rešenje bi bilo ograničeno trajanje odobrenja (Potencijalna unapređenja).

## Dodela roditelja i H deteta

Celo stablo, budžeti iz `alati\stablo.bat` (600, 250, 300 i 200 kW), 100 uređaja po 100 zahteva od
1 do 20 kW. Svih 10.000 zahteva je dobilo odgovor (3.535 odobreno, 6.465 odbijeno), bez izgubljenih
i duplih. Prikaz Izvora posle smirivanja:

| Roditelj | Dodeljeno deci | H dece | Slaže se |
|-|-|-|-|
| Izvor | 38,714 kW | koren 38,714 | da |
| Koren | U = 38,714 kW | Region 1 26,786 + Region 2 11,928 | da |
| Region 2 | U = 11,928 kW | Podregion 11,928 | da |

Na svim čvorovima je R = W = 0, a na Regionu 1 i Podregionu U = 0. Prekršaja budžeta nema. Isto
slaganje je dobijeno i posle pada Izvora pod opterećenjem (T4-A5), u sva tri pokretanja.

## Trag jednog zahteva

Iz istog merenja, `Putanje.exe ... --zahtev 1051:1`. Zahtev je prošao sve nivoe i dobio odgovor za
2,699 ms:

| Čvor | Pošiljalac | req_id | Snaga | Odluka | up_req_id | odgovor_req_id |
|-|-|-|-|-|-|-|
| 4 (Podregion) | uređaj 1051 | 1 | 12,337 kW | odobreno | 14 | 14 |
| 3 (Region 2) | 4 | 14 | 12,337 kW | odobreno | 14 | 14 |
| 1 (koren) | 3 | 14 | 12,337 kW | odobreno | 39 | 39 |
| 0 (Izvor) | 1 | 39 | | Izvor ne vodi trag | | |

`up_req_id` svakog čvora jednak je `req_id` u sledećem redu, a `odgovor_req_id` potvrđuje da je
zahtev odobren baš pri obradi tog odgovora.

Raspodela svih 3.535 odobrenih zahteva iz ovog merenja:

| Grupa | Zahteva |
|-|-|
| `lokalno` | 2.358 |
| `medjucvor` | 86 |
| `koren` | 146 |
| `izvor` | 58 |
| `pokriven` | 409 |
| `druga_snaga` | 478 |
| `bez_putanje` | 0 |

## Stress test 2: vreme odobravanja

Meri se koliko uređaj čeka odobrenje kada ga daje ulazni agregator, koren ili Izvor, sa Regiona 1
(dubina do korena 2) i sa Podregiona (dubina 3). Kod je `main` (`14d9629`), v142 Release x64.

**Postavka:** celo stablo, Izvor i koren sa 9.000 kW, ostali čvorovi sa 4.000 kW, zahtevi od 1 do
5 kW. Budžeti su veliki da se ništa ne bi odbijalo. Pre merenja je pušteno 100 uređaja, da se napravi
rezerva, i proveren je prikaz Izvora:

| Slučaj | `--prag-viska` korena | ostali čvorovi | Početno stanje |
|-|-|-|-|
| ulazni agregator | 100 | 100 | rezerva na Regionu 1 i Podregionu |
| koren | 100 | 0 | rezerva samo na korenu, ostali H = 0 |
| Izvor | 0 | 0 | svi H = 0 |

Sve je izmereno u tri kruga i rezultati su spojeni. Vremena su u milisekundama (QPC u Potrošaču), a u
tabele ulaze samo zahtevi sa dokazanom putanjom.

**Kriterijum broja uzoraka** odredio je tim, jer asistenti nisu bili dostupni: za merenje sa 10
uređaja najmanje 500 uzoraka po grani u svakom krugu i 1.500 u sva tri kruga zajedno. Tako p99
počiva na bar 15 vrednosti, pa ga ne određuje nekoliko pojedinačnih zastoja. Kriterijum je ispunjen
u svakom krugu: najmanje je bilo 917 uzoraka (Izvor sa Regiona 1). Za 100 uređaja praga nema, jer
tada zahtevi uglavnom dele snagu iz tuđih upita; ti rezultati služe za poređenje.

### Bez opterećenja

Jedan uređaj na jednoj grani, 1.000 zahteva po krugu. Svi zahtevi su završili u ciljnoj grupi.

| Odobrava | Ulaz | Uzoraka | p50 | p95 | p99 | max |
|-|-|-|-|-|-|-|
| ulazni agregator | Region 1 | 3.000 | 0,128 | 0,193 | 0,217 | 3,263 |
| ulazni agregator | Podregion | 3.000 | 0,117 | 0,195 | 0,225 | 7,157 |
| koren | Region 1 | 3.000 | 0,308 | 0,428 | 0,467 | 3,859 |
| koren | Podregion | 3.000 | 0,490 | 0,684 | 0,735 | 6,032 |
| Izvor | Region 1 | 3.000 | 0,431 | 0,607 | 0,648 | 10,377 |
| Izvor | Podregion | 3.000 | 0,619 | 0,853 | 0,904 | 6,480 |

### Pod opterećenjem, 10 uređaja po 1.000 zahteva

| Odobrava | Ulaz | Uzoraka | p50 | p95 | p99 | max |
|-|-|-|-|-|-|-|
| ulazni agregator | Region 1 | 15.000 | 0,165 | 0,259 | 0,340 | 9,234 |
| ulazni agregator | Podregion | 15.000 | 0,164 | 0,263 | 0,343 | 9,223 |
| koren | Region 1 | 8.197 | 0,369 | 0,515 | 0,593 | 15,619 |
| koren | Podregion | 6.485 | 0,551 | 0,733 | 0,832 | 16,202 |
| Izvor | Region 1 | 3.481 | 0,507 | 0,671 | 0,764 | 16,595 |
| Izvor | Podregion | 6.092 | 0,677 | 0,861 | 0,936 | 15,770 |

### Pod opterećenjem, 100 uređaja po 100 zahteva

| Odobrava | Ulaz | Uzoraka | p50 | p95 | p99 | max |
|-|-|-|-|-|-|-|
| ulazni agregator | Region 1 | 14.873 | 0,472 | 0,833 | 1,036 | 6,095 |
| ulazni agregator | Podregion | 14.895 | 0,524 | 0,925 | 1,253 | 6,406 |
| koren | Region 1 | 1.016 | 0,516 | 1,244 | 1,442 | 5,008 |
| koren | Podregion | 850 | 0,700 | 1,250 | 1,396 | 15,867 |
| Izvor | Region 1 | 610 | 0,674 | 1,705 | 1,893 | 15,292 |
| Izvor | Podregion | 746 | 0,806 | 1,879 | 2,084 | 15,392 |

### Svi zahtevi po grupama

Po 30.000 zahteva u svakom redu. Nema odbijenih, isteklih, izgubljenih ni zahteva bez dokazane putanje.

| Slučaj | Uređaja | ciljna grupa | `pokriven` | `druga_snaga` | ostalo |
|-|-|-|-|-|-|
| ulazni agregator | 10 | 30.000 | 0 | 0 | 0 |
| ulazni agregator | 100 | 29.768 | 109 | 102 | 21 (`izvor`) |
| koren | 10 | 14.682 | 6.461 | 8.857 | 0 |
| koren | 100 | 1.866 | 18.231 | 9.888 | 15 (`izvor`) |
| Izvor | 10 | 9.573 | 8.589 | 11.838 | 0 |
| Izvor | 100 | 1.356 | 17.957 | 10.687 | 0 |

Sa više uređaja zahtevi sve češće dele snagu iz tuđih upita i povrata, pa sve manje njih zaista čeka
odgovor na svoj upit.

### Opterećenje računara

Proseci iz PerfMon brojača, na svake 1 s. „Mirno“ je stanje kada stablo radi, a uređaja nema.

| Slučaj | Opterećenje | CPU ceo računar | TCP segmenata/s | Promena konteksta/s: sistem | naši programi | Niti | Memorija |
|-|-|-|-|-|-|-|-|
| ulazni agregator | mirno | 17,5% | 167 | 32.191 | 407 | 35 | 31 MB |
| ulazni agregator | 10 uređaja | 19,4% | 3.489 | 37.734 | 2.187 | 50 | 33 MB |
| ulazni agregator | 100 uređaja | 19,7% | 9.454 | 33.534 | 3.587 | 140 | 37 MB |
| koren | mirno | 16,6% | 52 | 42.711 | 398 | 35 | 31 MB |
| koren | 10 uređaja | 16,0% | 5.634 | 32.803 | 3.505 | 50 | 33 MB |
| koren | 100 uređaja | 19,9% | 11.142 | 49.433 | 4.687 | 140 | 37 MB |
| Izvor | mirno | 23,3% | 162 | 42.546 | 405 | 35 | 31 MB |
| Izvor | 10 uređaja | 17,4% | 7.267 | 28.337 | 4.091 | 50 | 33 MB |
| Izvor | 100 uređaja | 18,2% | 12.806 | 37.607 | 5.483 | 140 | 37 MB |

Niti i memorija su zbir za Izvor, četiri agregatora i Potrošač. CPU, TCP i prva kolona promena
konteksta su za ceo računar, na kom su tokom merenja radili i drugi programi: zato je i „mirno“
17–23%. Promene konteksta naših programa rastu sa opterećenjem, a broj niti, memorija i broj
handle-ova agregatora tokom opterećenja se ne menjaju.

### Zaključak

- **Svaki agregator na putu do korena dodaje oko 0,18 ms.** Bez opterećenja p50 je 0,12–0,13 ms
  lokalno, 0,31 ms do korena sa Regiona 1 i 0,49 ms sa Podregiona.
- **Upit Izvoru dodaje još oko 0,12 ms** (0,43 ms sa Regiona 1 i 0,62 ms sa Podregiona).
- **Rezerva se isplati:** lokalno odobrenje sa Podregiona je oko četiri puta brže nego preko korena.
- **I pod opterećenjem p99 ostaje oko 2 ms ili manje** (najviše 2,08 ms, Izvor sa Podregiona i 100
  uređaja), a rok je 5 s.

### Napomene

- **Ranije merenje.** Prethodno merenje (isti postupak, na kodu `faaaf89`) dalo je isti raspored grupa
  i iste zaključke, sa p50 do oko 0,06 ms većim. Ovo merenje je konačno.
- **Razlike između krugova.** Najveća razlika p50 između krugova bez opterećenja je 0,23 prema 0,34 ms
  (koren sa Regiona 1). Najveća vremena, do 16,6 ms, su retki pojedinačni slučajevi.
- **Provera.** Grupe i percentili su izračunati i odvojenom skriptom, za svih 198.000 zahteva, sa istim
  rezultatom. Prekršaja budžeta nije bilo.

## Kako ponoviti

Celo stablo: u `alati\stablo.bat` postaviti `TRAG=1` i pokrenuti ga. Kada se Potrošač završi i
prikaz Izvora smiri, programe ugasiti sa `q`, pa pokrenuti `Putanje.exe` (vidi README).

Primer za T4-A1 (svaki program u svom prozoru, Potrošač četiri puta redom):

```
Izvor.exe --port 6000 --ukupno 1000
Agregator.exe --id 1 --port 6001 --budzet 100 --roditelj 127.0.0.1:6000 --prag-viska 100 --trag trag_1.csv
Agregator.exe --id 2 --port 6002 --budzet 100 --roditelj 127.0.0.1:6001 --prag-viska 100 --trag trag_2.csv
Potrosac.exe --agregator 127.0.0.1:6002 --prvi-id 1000 --uredjaja 2 --snaga 60 --zadrzavanje-ms 700
Potrosac.exe --agregator 127.0.0.1:6002 --prvi-id 1010 --snaga 40
Potrosac.exe --agregator 127.0.0.1:6002 --prvi-id 1020 --snaga 80
Potrosac.exe --agregator 127.0.0.1:6002 --prvi-id 1030 --snaga 120
```

Za T4-A3 Izvoru dodati `--kasnjenje-ms 6000` i povezati četiri agregatora u niz. Nasilno gašenje
je `taskkill /F /PID`.

Stress test 2 i T4-Z pokreću skripte `alati/merenja/t2.py` (obrada `t2_obrada.py`) i
`alati/merenja/t4z.py`; komande su u `alati/merenja/README.md`.

Za odložen opoziv (T4-Z) uređaj A se pokreće ovako, sa N = 1000, 5000 ili 10000, a Region 1 se gasi oko
0,5 s kasnije:

```
Potrosac.exe --agregator 127.0.0.1:6002 --prvi-id 1000 --snaga 100 --zadrzavanje-ms 60000 --spor --spor-ms N --csv a.csv
```

Za T4-K1 (Izvor na 7000, koren ID 1 na 7001, Region ID 2 na 7002 sa budžetom 20000):

```
Potrosac.exe --agregator 127.0.0.1:7002 --prvi-id 5000 --zahteva 10000 --snaga 0.001-0.001 --spor
Potrosac.exe --agregator 127.0.0.1:7002 --prvi-id 2000 --uredjaja 100 --zahteva 100 --snaga 1-20 --zadrzavanje-ms 10
```

Drugi Potrošač se pokreće 1,5 s posle sporog. Za dupli ID u T4-K2 se drugi Agregator pokreće sa
istim `--id 2`, a drugi Potrošač sa istim `--prvi-id`. Trenutke gašenja i ponovne zahteve je pri ovom merenju zadavala pomoćna
skripta koja nije u repozitorijumu.
