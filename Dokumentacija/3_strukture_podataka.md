# 3. Strukture podataka

Sve strukture su napisane samostalno, bez STL-a, u C++17. Memorija se zauzima sa
`malloc`/`calloc` i oslobađa u funkciji `..._Oslobodi`, koja sme da se pozove više puta. Svaka
struktura ima svoj fajl sa testovima u projektu `Tests`; testovi se pokreću iz `Tests.exe`
(svi) ili `Tests.exe Prefiks_` (samo jedna grupa).

## 3.1. Strukture mrežnog dela (Konstantin)

| Struktura | Fajl | Gde se koristi | Testovi |
|-|-|-|-|
| Kružni bafer bajtova | `Common/kruzni_bafer.h` | jedan po vezi u T_io i u niti uređaja | `test_kruzni_bafer.cpp`, 7 |
| Blokirajući red poruka | `Common/red.h` | ulazni i izlazni red agregatora | `test_red.cpp`, 13 |
| Red novih soketa | `Network/red_soketa.h` | jedan po T_io niti | `test_red_soketa.cpp`, 4 |
| Proširivi bafer bajtova | `Common/bajt_bafer.h` | izlazni bafer svake veze u T_send | `test_bajt_bafer.cpp`, 5 |
| Mapa soket → veza | `Network/mapa_veza.h` | zapisi veza u T_send | `test_mapa_veza.cpp`, 6 |
| Sortiranje i percentili | `Common/statistika.h` | izveštaj Potrošača (p50, p95, p99) | `test_statistika.cpp`, 7 |

**Kružni bafer bajtova.** Niz fiksne veličine (4 KB po vezi) sa indeksom početka i brojem
bajtova. `recv()` upisuje na kraj, a `Protokol_Izvuci` sa početka vadi samo cele poruke: vraća
1 za celu poruku, 0 kada poruka još nije cela i -1 za neispravan format. Poruka koja pređe kraj
niza čita se iz dva dela. Testovi pokrivaju nulti kapacitet, delimičan upis i čitanje, prelazak
preko kraja niza, čitanje zaglavlja i tela poruke iz dva dela i upis direktno u slobodan deo
niza. Poruku koja stigne u delovima ili dve u jednom slanju proverava test prijema
`Mreza_PorukaUDelovimaIDveUJednomSlanju`.

**Blokirajući red poruka.** Proširivi kružni niz kopija poruka (FIFO), zaštićen jednom
`CRITICAL_SECTION` i sa dve `CONDITION_VARIABLE` (nije prazan, nije pun). Niz počinje od 256
mesta i udvostručava se do 65.536; kada je red pun, `Red_Stavi` čeka. `Red_Uzmi` razlikuje tri
ishoda: preuzeta poruka, isteklo čekanje i zatvoren prazan red. `Red_Zatvori` budi sve koji čekaju
i odbija nove upise, a već upisane poruke se i dalje preuzimaju. `Red_ZavrsiUlaz` u istoj
operaciji dodaje SHUTDOWN kao poslednju poruku i zatvara red; za nju niz uvek ima rezervisano
mesto, pa uspeva i na punom redu i bez nove alokacije. Testovi pokrivaju proširenje kada su
poruke u dva dela niza, čekanje na punom i praznom redu, lažna buđenja, zatvaranje dok neko čeka
i četiri proizvođača sa jednim potrošačem bez gubitaka i duplikata.

**Red novih soketa.** Fiksni FIFO identiteta veza (soket i broj veze) sa jednom
`CRITICAL_SECTION`. Ne blokira: pun ili zatvoren red odbija upis. Posle upisa pošiljalac budi
T_io preko njenog UDP soketa. Soketi koji ostanu u redu pri gašenju zatvara glavna nit.

**Proširivi bafer bajtova.** Neposlati bajtovi jedne veze su uvek u jednom neprekinutom delu
niza, pa ih jedan `send()` može poslati sve. Pri dodavanju se ostatak pomera na početak ili se
niz udvostručava. Kada se bafer isprazni, a niz je veći od praga zadržavanja, niz se oslobađa,
da veza koja je jednom imala veliki zaostatak ne bi zauvek držala tu memoriju.

**Mapa soket → veza.** Tanak omotač oko zasebne instance Aleksine hash mape (HashMap iz A1), sa
ključem koji je 64-bitna vrednost soketa i vrednošću koja je pokazivač na zapis veze u T_send.
Zapis veze ostaje i posle zatvaranja soketa, sa poslednjim brojem veze, pa se zakasnele poruke za
staru vezu odbacuju i kada Windows isti broj soketa da novoj vezi. Broj zapisa je zato ograničen
brojem različitih vrednosti soketa koje su bile u upotrebi.

**Sortiranje i percentili.** Heap sort u mestu, O(n log n) bez dodatne memorije, i percentil po
pravilu najbližeg ranga (indeks ⌈p · n / 100⌉ − 1). Izveštaj Potrošača od kašnjenja svih
odgovora pravi raspodelu: broj, minimum, p50, p95, p99, maksimum i zbir.

Pored struktura, testovima su pokriveni i ostali moduli mrežnog dela: protokol (14 testova),
soketi i buđenje (9), konfiguracija (13), prijem T_accept i T_io (10), slanje T_send (14),
T_roditelj (9), T_tajmer (5), životni ciklus čvora (6), nit uređaja (16) i izveštaj Potrošača (8).
Ukupno 146 testova.

## 3.2. Strukture obrade i Izvora (Aleksa)

> **Piše Aleksa (D4).** Hash mapa (HashMap, A1), dvostruko spregnuta lista čekanja, red
> karantina, stablo čvorova Izvora (prvo dete, sledeći brat), stanje Izvora i trag zahteva, uz
> njihove testove (`test_hashmap.cpp` 12, `test_lista.cpp` 10, `test_karantin.cpp` 8,
> `test_stablo.cpp` 12, `test_izvor_stanje.cpp` 15) i testove obrade, prekida, Izvora i alata
> Putanje (`test_obrada.cpp` 38, `test_prekidi.cpp` 29, `test_izvor.cpp` 16,
> `test_putanja.cpp` 17). Ukupno 157 testova.
