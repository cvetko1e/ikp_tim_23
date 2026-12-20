# Testiranje sa pravim programima

Rezultati malih scenarija T4, poređenje dodela i trag jednog zahteva (zadatak A7). Scenariji i
očekivani ishodi su iz dokumenta PODELA_RADA, odeljak 6. Konačna merenja za stress testove i UMDH
nisu ovde.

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
