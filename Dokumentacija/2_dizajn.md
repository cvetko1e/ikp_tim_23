# 2. Dizajn

## 2.1. Dijagram komponenti

![Dijagram komponenti: Potrošač, Agregator, roditelj i Izvor](slike/komponente.png)

Dijagram prikazuje jedan agregator sa svim nitima, njegove klijente (uređaje i podređene
agregatore) levo i roditelja desno. Roditelj korena je Izvor, a roditelj regiona i podregiona je
drugi agregator. Plave kutije su niti, žute redovi između niti, a zelene strukture koje koristi
samo jedna nit. Izvorni crtež je `Dokumentacija/slike/komponente.svg`, koji se može otvoriti i
urediti u Visio-u.

**Obrazloženje.** Ceo dizajn polazi od zahteva da budžet nikad ne sme da se pređe, ni pod
velikim brojem istovremenih zahteva:

- **Samo jedna nit, T_obrada, menja stanje budžeta.** Sve poruke svih veza (zahtevi, odgovori
  roditelja, prekidi veza, TICK) ulaze u jedan **ulazni red**, a T_obrada ih obrađuje jednu po
  jednu. Provera „ima li mesta“ i upis „odobreno“ su zato jedan neprekinut korak, a hash mape,
  lista čekanja i karantin ne trebaju zaključavanje. Paralelizam je u mreži, gde je stvarno
  potreban, a ne u odlučivanju.
- **Prijem i slanje su odvojeni od odlučivanja.** T_io niti samo čitaju sokete i od toka bajtova
  prave cele poruke, a jedna nit T_send iz **izlaznog reda** šalje odgovore neblokirajuće, preko
  izlaznog bafera svake veze. Tako dve niti nikad ne pišu na isti soket, redosled poruka po vezi
  je očuvan, a spor klijent zadržava samo svoje poruke.
- **Više T_io niti zbog ograničenja `select()`.** Na Windows-u `select()` prima najviše 64
  soketa. Svaka T_io prati do 63 veze i jedan UDP soket za buđenje, a nove niti nastaju po
  potrebi (k = ⌈broj veza / 63⌉, najviše 16, tj. 1008 veza).
- **Vreme ulazi kao poruka.** T_tajmer na svakih 100 ms stavlja TICK u ulazni red, pa i
  rokovi, karantin i STATUS prolaze kroz istu nit T_obrada, bez čitanja stanja iz druge niti.
- **Veza ka roditelju je obična veza.** T_roditelj samo otvara vezu i šalje REGISTER, a soket
  predaje istoj T_io kao i svaku drugu vezu. Odgovori roditelja ulaze kroz isti ulazni red.

## 2.2. Niti

| Program | Nit | Broj | Zadatak |
|-|-|-|-|
| Agregator | glavna nit | 1 | konfiguracija, pokretanje niti, čeka `q` ili Ctrl+C, uredno gašenje, završno stanje i trag |
| | T_accept | 1 | `accept()` na slušajućem soketu, predaja veze jednoj T_io kroz red novih soketa i buđenje |
| | T_io | k = ⌈veza / 63⌉ | `select()` nad do 63 veze i UDP soketom za buđenje, `recv()`, sastavljanje poruka, DISCONNECT i PARENT_DOWN |
| | T_obrada | 1 | sve odluke o budžetu, hash mape, lista čekanja, karantin, rokovi, STATUS (Aleksin deo) |
| | T_send | 1 | neblokirajući `send()` iz izlaznog reda, izlazni bafer po vezi, odvajanje sporog klijenta, `closesocket()` |
| | T_tajmer | 1 | TICK u ulazni red na svakih 100 ms, bez gomilanja propuštenih |
| | T_roditelj | 1 | `connect()` ka roditelju, REGISTER, ponovno povezivanje posle prekida |
| Izvor | glavna nit, T_prijem, T_ispis | 1 + 1 + 1 | T_prijem odobrava snagu korenu i upisuje STATUS u hash mapu i stablo čvorova, T_ispis ga ispisuje jednom u sekundi; mapu i stablo dele, pa ih štiti `CRITICAL_SECTION` |
| Potrošač | glavna nit, T_uredjaj | 1 + N | jedna nit po uređaju; glavna nit pušta sve uređaje istovremeno, čeka ih i pravi izveštaj |

Agregator sa jednom T_io niti ima 7 svojih niti. U merenjima Windows pokazuje 8 do 10 niti,
jer proces ima i privremene radne niti sistema (thread pool), koje Windows sam gasi kada miruju.

U Agregatoru niti dele samo redove. Ulazni i izlazni red su zaštićeni jednom `CRITICAL_SECTION`
i sa dve `CONDITION_VARIABLE` (nije prazan, nije pun). Red novih soketa jedne T_io niti štiti
`CRITICAL_SECTION`. Sve ostale strukture Agregatora koristi samo jedna nit. U Izvoru T_prijem i
T_ispis dele hash mapu i stablo čvorova, pa ih štiti zajednička `CRITICAL_SECTION`. Niti uređaja
u Potrošaču dele samo start i stop event i dva brojača (spremnih i registrovanih, `Interlocked`);
svaka vodi svoje zapise, a glavna nit ih čita tek kada se nit završi.

## 2.3. Redovi i baferi

| Struktura | Gde | Pravilo |
|-|-|-|
| **Ulazni red** | T_io, T_tajmer i glavna nit pišu, T_obrada čita | proširivi kružni niz od 256 do 65.536 poruka; kada je pun, proizvođač čeka. Za završnu poruku SHUTDOWN uvek postoji rezervisano mesto, pa gašenje uspeva i kada je red pun |
| **Izlazni red** | T_obrada i T_roditelj pišu, T_send čita | isti tip reda; T_obrada ga zatvara posle SHUTDOWN-a, pa T_send zna kada je poslednja poruka |
| **Red novih soketa** | T_accept i T_roditelj pišu, jedna T_io čita | fiksni FIFO, ne blokira; posle upisa pošiljalac budi T_io preko UDP soketa |
| **Kružni bafer po vezi** | T_io | 4 KB; TCP je tok bajtova, pa poruka može stići u delovima ili dve odjednom; iz bafera se vade samo cele poruke |
| **Izlazni bafer po vezi** | T_send | bajtovi koje soket još nije primio; ako pređe 64 KB ili se ne isprazni 5 s, klijent je prespor i veza se prekida |

Red kopira poruke, pa nijedna nit ne deli memoriju poruke sa drugom. Poruka nosi i **identitet
veze** (`IdVeze`: soket i lokalni broj uspostavljanja). Windows može isti broj soketa dati novoj
vezi, pa se stari događaj prepoznaje po broju veze i ne menja stanje nove veze.

## 2.4. Protokol

Svaka poruka ima zaglavlje od 4 bajta (tip i dužina tela, oba `uint16`) i telo. Svi celi brojevi
su u network byte order-u, a poruka se serijalizuje polje po polje, ne kao memorijska slika
strukture. Snaga je uvek ceo broj vati (`uint32_t`), pa se posle 10.000 odobrenja i otpuštanja
zbir vraća tačno na nulu; u kW se samo ispisuje.

| Tip | Poruka | Smer | Telo | Sadržaj |
|-|-|-|-|-|
| 1 | REGISTER | dete → roditelj | 9 B | uloga (uređaj ili agregator), id, budžet |
| 2 | REGISTER_ACK | roditelj → dete | 5 B | status (prihvaćen ili dupli ID), id roditelja |
| 3 | POWER_REQ | dete → roditelj | 12 B | req_id, snaga, rok_ms |
| 4 | POWER_RESP | roditelj → dete | 10 B | req_id, odobreno, razlog, snaga |
| 5 | RELEASE | dete → roditelj | 8 B | req_id (0 za agregator), snaga |
| 6 | STATUS | agregator → roditelj, do Izvora | 32 B | id, id roditelja, B, H, U, R, W, broj uređaja i dece |
| 7 | REVOKE | roditelj → dete | 1 B | razlog |

Prijemna strana proverava zaglavlje: nepoznat tip ili pogrešna dužina tela je greška protokola i
veza se prekida. Zato kružni bafer nikad ne čeka više od 36 bajtova jedne poruke. `req_id` na
jednoj vezi strogo raste od 1; ponovljen ili manji je takođe greška protokola. Razlozi odbijanja
su OK, BUDZET, ODOZGO (viši nivo nije odobrio), ROK, BEZ_RODITELJA i GASENJE.

Unutar procesa kroz redove idu i interne poruke, sa tipovima od 100 naviše, koje se nikad ne
šalju mrežom: TICK, DISCONNECT, PARENT_DOWN, PARENT_UP, SHUTDOWN, ZATVORI (T_send zatvara soket
posle čišćenja stanja) i PREKINI (T_send pošalje ono što je za vezu već u redu, pa je prekine).

## 2.5. Registracija

1. Dete (uređaj ili podređeni agregator) otvori vezu i pošalje REGISTER.
2. Roditelj proverava ulogu i ID. Ako je ID slobodan, odgovara REGISTER_ACK „prihvaćen“ sa svojim
   ID-jem. Ako ID već postoji, šalje REGISTER_ACK „dupli ID“, pa PREKINI za novu vezu, a postojeću
   zadržava.
3. Veza je **aktivna tek posle prihvaćenog REGISTER_ACK**. Dete pre toga ne šalje POWER_REQ,
   RELEASE ni STATUS, a zahtev sa neregistrovane veze roditelj ne odobrava i na njega ne
   odgovara.
4. Odbijeno dete pokušava ponovo posle 2 s. T_roditelj uz to između početaka dva pokušaja pravi
   razmak od najmanje 1 s, pa se ni odbijen agregator ne povezuje u krug.

Na strani agregatora T_roditelj stavlja REGISTER u izlazni red **pre** nego što soket preda T_io,
a T_io stavlja PARENT_UP u ulazni red pre prve poruke sa te veze. Zato roditelj uvek prvo vidi
REGISTER, a T_obrada uvek prvo vidi PARENT_UP. Uređaji Potrošača se registruju pre zajedničkog
početka, pa nijedan zahtev ne krene pre potvrde.

## 2.6. Ponovno povezivanje

- **Pri startu** T_roditelj pokušava `connect()` odmah, a posle neuspeha ponovo posle 1 s, dok ne
  uspe ili dok se program ne gasi. Redosled pokretanja programa zato nije bitan: stablo se
  sastavi i kada se agregatori pokrenu pre Izvora.
- **Posle prekida veze ka roditelju** T_io stavlja PARENT_DOWN u ulazni red. T_obrada poništava
  sve dodele u svom podstablu (REVOKE deci, H = U = R = W = 0), šalje ZATVORI za stari soket i tek
  posle 2 s (karantin) traži od T_roditelj novu vezu (`Roditelj_PonovoPovezi`). Za to vreme stari
  korisnici u podstablu prestaju da troše snagu, pa nova odobrenja ne mogu da se preklope sa
  starim. Pravila budžeta pri prekidu i karantin opisana su u odeljku 2.10.
- **Uređaj** posle prekida veze smatra da više nema snagu, ponovo se povezuje (do 10 pokušaja) i
  nastavlja sa sledećim req_id. Odgovor koji stigne pre potvrde nove veze ne pripisuje se novoj
  vezi.

Stari događaji se prepoznaju po identitetu veze: PARENT_DOWN, odgovor ili ZATVORI za vezu koja
više nije trenutna ne menja stanje nove veze. To je provereno i testovima bez soketa i na
pravim programima (T4-K2).

## 2.7. Uredno gašenje

Na `q` ili Ctrl+C (i pri zatvaranju prozora) Agregator se gasi ovim redom:

1. Glavna nit postavlja stop event, zatvara slušajući soket i zaustavlja T_accept, T_roditelj i
   T_tajmer.
2. U ulazni red stavlja SHUTDOWN kao poslednju poruku i zatvara red za upis (u istoj operaciji,
   pod istim zaključavanjem).
3. T_obrada na SHUTDOWN odbija zahteve koji čekaju (GASENJE), svim klijentima šalje REVOKE,
   zatvara izlazni red i izlazi.
4. T_send prazni izlazni red i bafere najviše 1 s i izlazi.
5. Glavna nit budi svaku T_io; ona zatvara preostale sokete i izlazi.
6. Glavna nit čeka sve niti, ispisuje završno stanje i proveru invarijanti, upisuje trag (uz
   `--trag`), oslobađa memoriju i poziva `WSACleanup()`.

Izvor i Potrošač se gase na isti način, preko stop event-a. Niti uređaja ne šalju nove zahteve,
prekidaju čekanje najkasnije za 100 ms i zatvaraju sokete. Izmereno pod opterećenjem (T4-K3):
Potrošač izlazi za 44–155 ms, Izvor za 126–189 ms, a Agregator za 84–128 ms; koren čiji roditelj
ne radi do 1 s, jer `connect()` u toku traje najviše 1 s.

**Izlazni kodovi.** Agregator vraća 0 posle urednog gašenja, a 3 ako je bilo prekršaja budžeta
ili invarijante ne važe. Potrošač vraća 0 samo ako je svaki krug prošao proveru, a 3 ako nije ili
je test prekinut. Za pogrešne argumente oba vraćaju 2, a za ostale greške 1.

## 2.8. Spor klijent

Klijent koji prestane da čita ne sme da zaustavi ostale. T_send zato nikad ne čeka na jedan
soket: poruke za tu vezu ostaju u njenom izlaznom baferu, a T_send prelazi na sledeću. Kada bafer
pređe 64 KB ili se ne isprazni 5 s, T_send prekida vezu (`shutdown`) i budi T_io, pa veza ide
uobičajenim putem prekida, uključujući i karantin njene snage. Na pravim programima (T4-K1)
ostalih 100 uređaja dobija sve odgovore dok spor klijent ne čita, sa p99 kašnjenjem od oko 3 ms,
kao i bez njega.

## 2.9. Potrošač

Potrošač pravi po jednu nit za svaki uređaj. Uređaji se prvo registruju, pa ih glavna nit pušta
istovremeno preko zajedničkog event-a. Uz `--agregator2` prva polovina uređaja ide na jednu, a
druga na drugu granu stabla, u istom procesu. Svaki uređaj šalje zahteve redom, čeka odgovor
najviše rok + 300 ms, odobrenu snagu drži zadato vreme i vraća je sa RELEASE. Sve vreme čita
poruke, pa REVOKE vidi odmah i od tada snagu više ne koristi. Kašnjenje se meri sa
`QueryPerformanceCounter`.

Na kraju glavna nit sabira statistiku svih uređaja i ispisuje ishode, gubitke, duplikate i
raspodelu kašnjenja (p50, p95, p99, max). Poslednji red je provera: svaki uređaj je registrovan i
poslao je sve zahteve, svaki zahtev ima tačno jedan konačan odgovor (odobreno + odbijeno =
poslato) i nema izgubljenih ni duplih odgovora. Uz `--csv` upisuje jedan red po zahtevu, a
`--krugova` i `--pauza` ponavljaju test u istom procesu, za snimke memorije (T3).

U režimu sporog klijenta (`--spor`) uređaj pre povezivanja smanjuje prijemni bafer soketa na
4 KB, pošalje sve zahteve bez čitanja i čeka. Bez toga bi Windows sam povećavao prijemni bafer i
nepročitani odgovori bi stali u kernel, pa agregator sporog klijenta ne bi ni primetio.

## 2.10. Budžet, invarijante, rokovi i prekidi

> **Piše Aleksa (D3).** Ovaj odeljak obuhvata: oznake B, H, U, R i W i invarijantu
> `U ≤ H`, `H + R ≤ B`, `U + W ≤ H + R`; obradu zahteva i primer deficita; rokove po dubini
> stabla (MARGINA 300 ms); povrat snage i prag viška; prekide veza, REVOKE i karantin od 2 s sa
> pretpostavkama i ograničenjem. Osnova je `DIZAJN.md`, odeljci „Stanje agregatora i
> invarijanta“, „Obrada zahteva“, „Rokovi po dubini stabla“ i „Prekid veze“.
