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
| T4-Z | opoziv odložen preko 2 s | izmeriti trajanje preklapanja | | nije urađeno |
| T4-K1 | 100 veza, više od 64 sa neposlatim podacima, spor klijent | | | popunjava Konstantin |
| T4-K2 | dupli ID, poruka pre potvrde, ponovna veza i stari događaj | | | popunjava Konstantin |
| T4-K3 | pun red, prekid tokom slanja, nedostupan roditelj, q i Ctrl+C | | | popunjava Konstantin |

Delovi koji zahtevaju tačan redosled poruka ne mogu pouzdano da se izazovu preko mreže, pa ih
dokazuju testovi bez soketa:

| Oznaka | Šta | Test |
|-|-|-|
| T4-A1 | FIFO i odbijanje sa kraja liste | `Obrada_FifoBezPreskakanja`, `Obrada_OdbijanjeSaKraja` |
| T4-A2 | dupli RELEASE uređaja | `Obrada_ReleaseUredjaja` |
| T4-A3 | odgovor između dva TICK-a posle isteka | `Prekidi_OdgovorIzmedjuTickova` |
| T4-A4 | STATUS deteta pre roditelja | `Stablo_DetePreRoditelja` |
| T4-A5 | upit i RELEASE(0, x) sa opozvane veze | `Prekidi_OpozvanoDete` |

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
(dubina do korena 2) i sa Podregiona (dubina 3). Kod je `main` (`faaaf89`), v142 Release x64.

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

### Bez opterećenja

Jedan uređaj na jednoj grani, 1.000 zahteva po krugu. Svi zahtevi su završili u ciljnoj grupi.

| Odobrava | Ulaz | Uzoraka | p50 | p95 | p99 | max |
|-|-|-|-|-|-|-|
| ulazni agregator | Region 1 | 3.000 | 0,146 | 0,216 | 0,249 | 1,016 |
| ulazni agregator | Podregion | 3.000 | 0,141 | 0,210 | 0,241 | 0,364 |
| koren | Region 1 | 3.000 | 0,362 | 0,452 | 0,500 | 3,561 |
| koren | Podregion | 3.000 | 0,571 | 0,695 | 0,753 | 10,511 |
| Izvor | Region 1 | 3.000 | 0,421 | 0,617 | 0,679 | 5,668 |
| Izvor | Podregion | 3.000 | 0,598 | 0,849 | 0,906 | 2,043 |

### Pod opterećenjem, 10 uređaja po 1.000 zahteva

| Odobrava | Ulaz | Uzoraka | p50 | p95 | p99 | max |
|-|-|-|-|-|-|-|
| ulazni agregator | Region 1 | 15.000 | 0,209 | 0,332 | 0,417 | 6,050 |
| ulazni agregator | Podregion | 15.000 | 0,211 | 0,338 | 0,421 | 8,815 |
| koren | Region 1 | 8.283 | 0,366 | 0,519 | 0,599 | 15,404 |
| koren | Podregion | 7.685 | 0,555 | 0,746 | 0,828 | 16,035 |
| Izvor | Region 1 | 3.026 | 0,510 | 0,659 | 0,759 | 23,508 |
| Izvor | Podregion | 6.340 | 0,685 | 0,880 | 0,958 | 16,460 |

### Pod opterećenjem, 100 uređaja po 100 zahteva

| Odobrava | Ulaz | Uzoraka | p50 | p95 | p99 | max |
|-|-|-|-|-|-|-|
| ulazni agregator | Region 1 | 14.843 | 0,545 | 1,159 | 1,414 | 1,891 |
| ulazni agregator | Podregion | 14.881 | 0,498 | 1,110 | 1,388 | 1,853 |
| koren | Region 1 | 888 | 0,508 | 1,501 | 1,803 | 1,905 |
| koren | Podregion | 797 | 0,742 | 1,485 | 1,672 | 1,816 |
| Izvor | Region 1 | 509 | 0,787 | 1,503 | 1,642 | 3,624 |
| Izvor | Podregion | 1.072 | 0,858 | 1,574 | 1,798 | 1,898 |

### Svi zahtevi po grupama

Po 30.000 zahteva u svakom redu. Nema odbijenih, isteklih, izgubljenih ni zahteva bez dokazane putanje.

| Slučaj | Uređaja | ciljna grupa | `pokriven` | `druga_snaga` | ostalo |
|-|-|-|-|-|-|
| ulazni agregator | 10 | 30.000 | 0 | 0 | 0 |
| ulazni agregator | 100 | 29.724 | 135 | 126 | 15 (`izvor`) |
| koren | 10 | 15.968 | 5.883 | 8.149 | 0 |
| koren | 100 | 1.685 | 18.599 | 9.710 | 6 (`izvor`) |
| Izvor | 10 | 9.366 | 8.379 | 12.255 | 0 |
| Izvor | 100 | 1.581 | 17.888 | 10.531 | 0 |

Sa više uređaja zahtevi sve češće dele snagu iz tuđih upita i povrata, pa sve manje njih zaista čeka
odgovor na svoj upit.

### Opterećenje računara

Proseci iz PerfMon brojača, na svake 1 s. „Mirno“ je stanje kada stablo radi, a uređaja nema.

| Slučaj | Opterećenje | CPU ceo računar | TCP segmenata/s | Promena konteksta/s: sistem | naši programi | Niti | Memorija |
|-|-|-|-|-|-|-|-|
| ulazni agregator | mirno | 13,2% | 136 | 31.269 | 399 | 35 | 31 MB |
| ulazni agregator | 10 uređaja | 13,9% | 3.398 | 26.670 | 2.254 | 50 | 33 MB |
| ulazni agregator | 100 uređaja | 17,5% | 9.516 | 38.257 | 3.799 | 140 | 37 MB |
| koren | mirno | 12,8% | 40 | 20.848 | 398 | 35 | 31 MB |
| koren | 10 uređaja | 15,5% | 5.646 | 46.696 | 3.575 | 50 | 33 MB |
| koren | 100 uređaja | 13,5% | 11.165 | 48.561 | 4.900 | 140 | 37 MB |
| Izvor | mirno | 12,4% | 59 | 26.027 | 395 | 35 | 31 MB |
| Izvor | 10 uređaja | 12,1% | 7.307 | 36.933 | 4.208 | 50 | 33 MB |
| Izvor | 100 uređaja | 10,9% | 12.911 | 31.575 | 5.609 | 140 | 37 MB |

Niti i memorija su zbir za Izvor, četiri agregatora i Potrošač. CPU, TCP i prva kolona promena
konteksta su za ceo računar, na kom su tokom merenja radili i drugi programi: zato je i „mirno“ oko
13%. Broj niti, memorija i broj handle-ova agregatora tokom opterećenja se ne menjaju.

### Zaključak

- **Svaki agregator na putu do korena dodaje oko 0,2 ms.** Bez opterećenja p50 je 0,14 ms lokalno,
  0,36 ms do korena sa Regiona 1 i 0,57 ms sa Podregiona. Upit Izvoru dodaje još 0,03–0,06 ms, što je
  manje od razlike između krugova.
- **Rezerva se isplati:** lokalno odobrenje sa Podregiona je oko četiri puta brže nego preko korena.
- **I pod opterećenjem p99 je ispod 2 ms,** a rok je 5 s.

### Napomene

- **Razlike između krugova.** p50 istog merenja nije isti u svakom krugu: najveća razlika bez
  opterećenja je 0,78 prema 0,46 ms (Izvor sa Podregiona). Najveća vremena, do 23,5 ms, su retki
  pojedinačni slučajevi. Računar nije bio rezervisan samo za merenje. Za konačni izveštaj
  merenje treba ponoviti sa ugašenim ostalim programima.
- **Broj uzoraka.** Najmanji broj još nije dogovoren. Sa 10 uređaja svaka grupa ima bar 3.000 uzoraka
  u tri kruga, ali za Izvor sa Regiona 1 dva kruga su pojedinačno imala manje od 1.000 (744 i 947).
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
je `taskkill /F /PID`. Trenutke gašenja i ponovne zahteve je pri ovom merenju zadavala pomoćna
skripta koja nije u repozitorijumu.
