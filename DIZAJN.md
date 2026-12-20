# Projekat 23 – Agregator / raspoređivač snage: dizajn (ispravljena verzija)

```mermaid
flowchart LR
    subgraph POT["Potrošač (Data source) – simulator"]
        TU(("T_uredjaj<br/>× N"))
        STAT[["Statistika kašnjenja<br/>po niti, spaja se na kraju"]]
    end
    PODAGG["Podređeni agregator<br/>(isti .exe)"]
    ROD["Roditelj<br/>(agregator ili Izvor)"]
    subgraph AGG["Agregator – verzija 2"]
        TA(("T_accept"))
        TRD(("T_roditelj<br/>connect i ponovno<br/>povezivanje"))
        TIO(("T_io × k<br/>select(): 63 soketa<br/>+ 1 za buđenje"))
        RX[["Kružni bafer po vezi<br/>sastavljanje poruka"]]
        UR[["Ulazni red<br/>proširivi kružni bafer"]]
        TOB(("T_obrada<br/>jedina menja stanje"))
        ST[/"Stanje: B, H, U, R, W"/]
        HM1[["HashMap<br/>socket → klijent<br/>+ ukupno odobreno"]]
        HM2[["HashMap<br/>(klijent, req_id) → odobreno"]]
        HM3[["HashMap<br/>up_req_id → upit naviše<br/>+ rok"]]
        WQ[["Lista čekanja FIFO<br/>zahtevi koji čekaju roditelja"]]
        KQ[["Red karantina<br/>snaga prekinutih veza"]]
        TT(("T_tajmer<br/>TICK na 100 ms"))
        IR[["Izlazni red<br/>proširivi kružni bafer"]]
        TSND(("T_send<br/>neblokirajući send()"))
        TXB[["Izlazni bafer po vezi<br/>neposlati bajtovi"]]
    end
    subgraph IZV["Izvor (Data destination)"]
        TPR(("T_prijem"))
        STI[/"Stanje Izvora<br/>ukupno, dodeljeno korenu"/]
        HMS[["HashMap id → čvor<br/>+ CRITICAL_SECTION"]]
        TREE[["Stablo čvorova<br/>prvo dete, sledeći brat"]]
        TIS(("T_ispis"))
        KON["Konzola:<br/>stanje stabla"]
    end
    TU --> STAT
    TU -.->|"connect"| TA
    PODAGG -.->|"connect"| TA
    TRD -.->|"connect"| ROD
    TA -- "novi soket + buđenje" --> TIO
    TRD -- "soket ka roditelju + buđenje" --> TIO
    TRD -- "REGISTER" --> IR
    TRD -- "PARENT_UP" --> UR
    TU -- "REGISTER / POWER_REQ / RELEASE" --> TIO
    PODAGG -- "REGISTER / POWER_REQ / RELEASE / STATUS" --> TIO
    ROD -- "REGISTER_ACK / POWER_RESP / REVOKE" --> TIO
    TIO --> RX
    RX -- "cela poruka" --> UR
    TIO -- "DISCONNECT / PARENT_DOWN" --> UR
    TT -- "TICK" --> UR
    UR --> TOB
    TOB <--> ST
    TOB <--> HM1
    TOB <--> HM2
    TOB <--> HM3
    TOB <--> WQ
    TOB <--> KQ
    TOB -- "ponovo poveži" --> TRD
    TOB -- "odgovori, upiti naviše, STATUS, REVOKE, ZATVORI" --> IR
    IR --> TSND
    TSND <--> TXB
    TSND -- "REGISTER_ACK / POWER_RESP / REVOKE" --> TU
    TSND -- "REGISTER_ACK / POWER_RESP / REVOKE" --> PODAGG
    TSND -- "REGISTER / POWER_REQ / RELEASE / STATUS" --> ROD
    ROD -. "kad je roditelj Izvor" .-> TPR
    TPR <--> STI
    TPR -- "STATUS (sa parent_id)" --> HMS
    HMS --> TREE
    TREE --> TIS
    TIS --> KON
```

**Napomena uz dijagram.** Dijagram prikazuje glavne tokove, a detalji su u tekstu. Strelica `PARENT_UP` polazi od T_roditelj jer on uspostavlja vezu, a samu poruku u ulazni red upisuje T_io kada od njega preuzme soket (vidi Prekid veze). Interna poruka `PREKINI`, koju T_obrada preko izlaznog reda šalje niti T_send, nije navedena na strelici (vidi Format poruka). Nisu nacrtani ni red novih soketa, preko kog T_accept i T_roditelj predaju veze niti T_io, ni glavna nit, koja pri gašenju stavlja SHUTDOWN u ulazni red.

## Kratak opis

Sistem čine tri konzolne aplikacije: **Potrošač** (simulator uređaja), **Agregator** (isti .exe za koren, region i podregion, uloga se zadaje argumentima) i **Izvor** (Data destination, priključen na koren). Podređeni agregator se na roditelja kači isto kao uređaj i koristi isti protokol, pa je za roditelja on samo još jedan potrošač.

**T_accept** prihvata veze, nove sokete predaje niti **T_io** i budi je preko soketa za buđenje. T_io preko `select()` čita neblokirajuće sokete. Bajtove svake veze slaže u njen **kružni bafer** jer TCP šalje tok bajtova, pa poruka može stići u delovima ili dve odjednom. Cele poruke stavlja u **ulazni red**. Soket veze ka roditelju takođe je u skupu koji T_io prati, pa odgovori roditelja ulaze istim putem. Vezu ka roditelju otvara nit **T_roditelj**, pri startu i ponovo posle svakog prekida.

**T_obrada** je jedini potrošač ulaznog reda i **jedina nit koja menja stanje budžeta i hash mape**. Zato tim strukturama ne treba lock, a provera „ima li mesta“ i upis „odobreno“ su jedan neprekinut korak, pa ni pod velikim brojem istovremenih zahteva budžet ne može da se pređe. Odgovore, upite naviše i STATUS poruke stavlja u **izlazni red**. Iz izlaznog reda ih šalje jedna nit **T_send**, neblokirajuće, preko izlaznog bafera svake veze. Zato je redosled poruka po soketu očuvan, dve niti nikad ne šalju na isti soket, a spor klijent ne zadržava ostale.

**T_tajmer** na svakih 100 ms stavlja poruku TICK u ulazni red. Na TICK, T_obrada odbija zahteve kojima je istekao rok, oslobađa snagu kojoj je istekao karantin i jednom u sekundi pravi STATUS. T_tajmer ne čita stanje, pa mu ne treba lock.

**Izvor** ima jednu vezu (koren). **T_prijem** odobrava snagu korenu iz ukupne snage Izvora i upisuje STATUS poruke u hash mapu čvorova i stablo. Pošto ista nit čeka vezu, prima poruke, prati karantin i po potrebi kasni sa odgovorom (za test rokova), T_prijem čeka na `select()` sa timeout-om, a ne na blokirajućem `accept()`/`recv()` ili `Sleep()`. Odložen odgovor čeka svoj trenutak slanja, a ostale poruke se za to vreme obrađuju. Uz svaki čvor pamti se vreme poslednjeg STATUS-a. **T_ispis** periodično ispisuje stablo sa uvlačenjem. STATUS stiže jednom u sekundi, pa se čvor od kog ništa nije stiglo duže od 3 s ispisuje sa oznakom „nedostupan“ i poslednjim poznatim vrednostima. Oznaka nestaje sa sledećim STATUS-om, a ako je u njemu drugi `parent_id`, čvor se premešta ispod novog roditelja. Hash mapu i stablo dele T_prijem i T_ispis, pa ih štiti CRITICAL_SECTION.

## Stanje agregatora i invarijanta

| Oznaka | Značenje |
| --- | --- |
| B | budžet dela mreže (iz konfiguracije, ne menja se) |
| H | koliko je roditelj trenutno odobrio ovom čvoru |
| U | koliko je ovaj čvor odobrio svojim uređajima i podređenim agregatorima |
| R | koliko je traženo od roditelja, a odgovor još nije stigao |
| W | zbir zahteva u listi čekanja (još nisu odobreni) |

**Invarijanta:** `U ≤ H` i `H + R ≤ B`. Dodatno važi `U + W ≤ H + R`: svaki zahtev koji čeka pokriven je snagom koju čvor već ima ili koju je već tražio.

- Odobrenje podređenom agregatoru ulazi u U roditelja i u H deteta, a dete odobrava samo iz svog H. Zato zbir odobrene snage u celom podstablu nikad ne prelazi B tog čvora.
- Zahtev ulazi u listu čekanja samo ako je `U + W + r ≤ B`, a upit naviše traži samo `U + W + r − (H + R)`, tj. ono što ni H ni već traženo R ne pokrivaju. Zato posle upita važi `H + R = U + W ≤ B`, pa ni istovremeni zahtevi ni upiti koji su na putu ne mogu zajedno da probiju B.
- Kada pukne veza sa klijentom, njegova snaga ostaje u U roditelja dok traje karantin. Zato invarijanta važi i dok se poništavanje odobrenja spušta niz podstablo (vidi Prekid veze).
- Snaga se čuva u **vatima kao ceo broj** (`uint32_t`), ne kao `double` u kW. Tako se posle 10.000 odobrenja i otpuštanja zbir vraća tačno na 0. U kW se samo ispisuje.

## Obrada zahteva

1. **POWER_REQ(req_id, r, rok_ms):** računa se `potrebno = U + W + r`, gde je W zbir zahteva koji već čekaju.
   - Ako je `potrebno ≤ H`, zahtev se odobrava odmah (`U += r`) i upisuje u HM2. Pošto je W uračunat, nov zahtev ne preskače one koji već čekaju.
   - Ako je `potrebno ≤ B`, ali je veće od H, zahtev ide u **listu čekanja** (`W += r`). Roditelju se šalje upit samo za `deficit = potrebno − (H + R)`. Ako je `deficit > 0`, onda `R += deficit` i upis u HM3, a upit nosi skraćen rok (vidi Rokovi po dubini stabla). Inače je snaga za ovaj zahtev već tražena i upit se ne šalje. Ako upit treba poslati, a veza ka roditelju ne postoji ili još nije potvrđena (REGISTER_ACK), ili je preostali rok prekratak, zahtev se odmah odbija (razlog BEZ_RODITELJA ili ROK) i ne upisuje se u listu.
   - Ako je `potrebno > B`, zahtev se odmah odbija (razlog BUDZET) jer ovaj deo mreže ne sme toliko da odobri.
2. **POWER_RESP od roditelja:** u HM3 se nađe na koji upit se odnosi, pa `R −= traženo`, `H += odobreno`. Zatim se lista čekanja prolazi od početka i zahtevi se odobravaju redom dok prvi u listi staje u H (`U += r`, `W −= r`). Pre svakog odobrenja proverava se rok: zahtev čiji je rok prošao između dva TICK-a odbija se (razlog ROK, `W −= r`). Ako roditelj nije odobrio sve, pa je `U + W > H + R`, zahtevi sa kraja liste odmah dobijaju odbijanje (razlog ODOZGO) dok ne bude `U + W ≤ H + R`. Tako ne čekaju istek roka.
3. **RELEASE(req_id, snaga):**
   - od uređaja: u HM2 se nađe koliko taj uređaj drži (iznosu iz poruke se ne veruje), pa `U −= odobreno`. RELEASE za nepoznat `req_id` (npr. posle REVOKE) se ignoriše;
   - od podređenog agregatora (`req_id = 0`): vraća se `snaga`, koja mora biti ≤ ukupno odobreno tom agregatoru iz HM1, inače je to greška protokola. Zatim `U −= snaga`.

   Zatim se ponovo prolazi kroz listu čekanja. Ako je lista prazna, a slobodne snage ima previše (npr. `H − U > 30% B`), višak se vraća roditelju (RELEASE sa `req_id = 0`). Dok neko čeka, višak se ne vraća, jer je ta snaga već uračunata za zahteve u listi.
4. **TICK:** zahtevi iz liste čekanja kojima je prošao rok iz POWER_REQ dobijaju odbijanje (razlog ROK, `W −= r`). Upit čiji je rok prošao bez odgovora tretira se kao odbijen (vidi Rokovi po dubini stabla). Zapisi kojima je istekao karantin skidaju se iz reda karantina (vidi Prekid veze). Isto se proverava i pre obrade svakog POWER_REQ i POWER_RESP, da odluka ne bi zavisila od toga kada je bio poslednji TICK.
5. **Prekid veze klijenta** (uređaja ili podređenog agregatora): iz HM1 se uzme ukupno odobreno tom klijentu i upiše u red karantina. Taj iznos ostaje u U još 2 s, pa se tek onda oduzima. Odmah se brišu njegova odobrenja iz HM2 i zahtevi iz liste čekanja (`W −=` njihov zbir). Šta se dešava sa uređajima ispod podređenog agregatora opisano je u odeljku Prekid veze.
6. **STATUS podređenog agregatora:** prosleđuje se naviše, do Izvora. Polja su u odeljku Format poruka.

## Format poruka

Svaka poruka ima **zaglavlje od 4 bajta** i telo. Svi celi brojevi se šalju u **network byte order** (big-endian): pri slanju `htons`/`htonl`, pri prijemu `ntohs`/`ntohl`. Poruka se ne šalje kao memorijska slika C strukture (zbog poravnanja polja i redosleda bajtova), nego se serijalizuje polje po polje u bajt bafer, redom kao u tabelama ispod.

**Zaglavlje**

| Polje | Tip | Bajtova | Opis |
| --- | --- | --- | --- |
| tip | uint16 | 2 | tip poruke |
| duzina | uint16 | 2 | dužina tela u bajtovima, bez zaglavlja |

| tip | Poruka | Smer | Telo |
| --- | --- | --- | --- |
| 1 | REGISTER | dete → roditelj | 9 B |
| 2 | REGISTER_ACK | roditelj → dete | 5 B |
| 3 | POWER_REQ | dete → roditelj | 12 B |
| 4 | POWER_RESP | roditelj → dete | 10 B |
| 5 | RELEASE | dete → roditelj | 8 B |
| 6 | STATUS | agregator → roditelj, prosleđuje se do Izvora | 32 B |
| 7 | REVOKE | roditelj → dete | 1 B |

Prijemna strana proverava zaglavlje. Ako je tip nepoznat ili `duzina` nije tačna dužina tela za taj tip, to je greška protokola i veza se zatvara (isti put kao prekid veze). Zato najduža poruka ima 36 B i kružni bafer veze nikad ne čeka više od toga.

Interne poruke (TICK, DISCONNECT, PARENT_DOWN, PARENT_UP, SHUTDOWN, ZATVORI, PREKINI) idu samo kroz redove unutar procesa, nikad preko mreže. Imaju tipove od 100 naviše. **PREKINI** (T_obrada → T_send) znači: pošalji ono što je za tu vezu već u redu, pa je prekini (`shutdown()`). Zatim T_io prijavi DISCONNECT, a T_obrada pošalje ZATVORI.

**REGISTER** (9 B)

| Polje | Tip | Bajtova | Opis |
| --- | --- | --- | --- |
| tip_klijenta | uint8 | 1 | 1 = uređaj, 2 = agregator |
| id | uint32 | 4 | id uređaja ili agregatora, jedinstven u sistemu |
| budzet | uint32 | 4 | B u W; 0 za uređaj |

**REGISTER_ACK** (5 B)

| Polje | Tip | Bajtova | Opis |
| --- | --- | --- | --- |
| status | uint8 | 1 | 0 = prihvaćen, 1 = id već postoji (roditelj zatim prekida novu vezu sa PREKINI, a postojeću zadržava; dete prijavljuje grešku i pokušava ponovo, vidi Ponovno povezivanje) |
| parent_id | uint32 | 4 | id roditelja; Izvor ima id 0 |

**POWER_REQ** (12 B)

| Polje | Tip | Bajtova | Opis |
| --- | --- | --- | --- |
| req_id | uint32 | 4 | strogo raste na istoj vezi i veći je od 0; uređaj broji od 1, agregator za upite naviše koristi svoj brojač `up_req_id`. Vrednost 0, ponovljena ili manja od prethodne je greška protokola i prekida vezu |
| snaga | uint32 | 4 | traženo r u W, mora biti > 0 |
| rok_ms | uint32 | 4 | za koliko ms pošiljalac mora da dobije odgovor |

**POWER_RESP** (10 B)

| Polje | Tip | Bajtova | Opis |
| --- | --- | --- | --- |
| req_id | uint32 | 4 | `req_id` iz POWER_REQ |
| odobreno | uint8 | 1 | 1 = odobreno, 0 = odbijeno |
| razlog | uint8 | 1 | 0 = OK, 1 = BUDZET, 2 = ODOZGO (viši nivo nije odobrio), 3 = ROK, 4 = BEZ_RODITELJA, 5 = GASENJE |
| snaga | uint32 | 4 | odobren iznos u W; 0 ako je odbijeno |

**RELEASE** (8 B)

| Polje | Tip | Bajtova | Opis |
| --- | --- | --- | --- |
| req_id | uint32 | 4 | uređaj: `req_id` odobrenog zahteva; agregator: 0 |
| snaga | uint32 | 4 | uređaj: ne koristi se, iznos se uzima iz HM2; agregator: koliko vraća |

**STATUS** (32 B)

| Polje | Tip | Bajtova |
| --- | --- | --- |
| id | uint32 | 4 |
| parent_id | uint32 | 4 |
| B | uint32 | 4 |
| H | uint32 | 4 |
| U | uint32 | 4 |
| R | uint32 | 4 |
| W | uint32 | 4 |
| br_uredjaja | uint16 | 2 |
| br_dece | uint16 | 2 |

**REVOKE** (1 B)

| Polje | Tip | Bajtova | Opis |
| --- | --- | --- | --- |
| razlog | uint8 | 1 | isti kodovi kao u POWER_RESP (u praksi 4 = BEZ_RODITELJA ili 5 = GASENJE) |

Primer: POWER_REQ sa `req_id = 7`, 50 kW i rokom 5000 ms (ukupno 16 B):

```
00 03 | 00 0C  | 00 00 00 07 | 00 00 C3 50     | 00 00 13 88
tip=3 | dužina | req_id = 7  | snaga = 50000 W | rok_ms = 5000
```

## Rokovi po dubini stabla

Rok se **nosi u poruci** (`rok_ms` u POWER_REQ) i smanjuje se na svakom nivou, pa viši nivo uvek odustaje pre nižeg.

- Uređaj šalje `rok_ms = 5000`, a sam čeka 5000 ms + MARGINA. Ako odgovor ne stigne ni tada, to se u testu broji kao izgubljen odgovor (mora ih biti 0).
- Čvor koji primi zahtev sa `rok_ms` mora da odgovori (odobreno ili odbijeno) najkasnije za `rok_ms`. Pamti apsolutni rok `vreme_prijema_ms + rok_ms`, jer se kroz mrežu šalje samo relativno vreme. `vreme_prijema_ms` je `GetTickCount64()` u trenutku kada je T_io primila celu poruku, a ne kada ju je T_obrada uzela iz ulaznog reda. Tako je i čekanje u redu uračunato u rok.
- Pre slanja upita naviše računa se preostalo vreme zahteva zbog kog se šalje (apsolutni rok minus trenutno vreme). Ako je `preostalo < 2 · MARGINA` (600 ms), upit se ne šalje i zahtev se odmah odbija (razlog ROK), jer odgovor ne bi stigao na vreme. Inače upit nosi `preostalo − MARGINA`. Provera ide pre oduzimanja, jer su vrednosti neoznačene.
- MARGINA = 300 ms pokriva TICK (rokovi se proveravaju svakih 100 ms) i prenos i obradu jednog nivoa. Sa početnih 5000 ms stablo može imati oko 15 nivoa.

Primer sa tri nivoa (kad je vreme obrade i prenosa zanemarljivo): uređaj šalje 5000, podregion šalje regionu 4700, region korenu 4400, koren Izvoru 4100. Koren mora da odgovori za 4400, region za 4700, podregion za 5000. Zato svaki odgovor, pa i odbijanje, stigne pre nego što niži nivo odustane.

Upit u HM3 pamti rok zahteva zbog kog je poslat. Ako odgovor ne stigne ni do tog roka (ne bi trebalo da se desi, osim pod ekstremnim opterećenjem), upit se tretira kao odbijen: `R −= traženo`, a zahtevi sa kraja liste se odbijaju kao u koraku 2. Upit ipak ostaje u HM3, označen kao istekao, da bi se zakasneli odgovor prepoznao. Snaga iz zakasnelog odobrenja odmah se vraća roditelju (RELEASE sa `req_id = 0`).

## Prekid veze

Pravilo je **fail-safe**: čvor ili uređaj koji nema vezu ka svom roditelju nema ni odobrenu snagu. Roditelj snagu takvog deteta daje drugima tek posle karantina.

**Veza ka roditelju pukne** (T_io vidi da je `recv()` vratio 0 ili grešku, pa stavlja PARENT_DOWN u ulazni red). T_obrada tada:

1. sve upite iz HM3 tretira kao odbijene i briše ih, pa je `R = 0`; odgovori na njih više ne mogu da stignu;
2. odbija sve zahteve iz liste čekanja (razlog BEZ_RODITELJA), pa je `W = 0`;
3. svakom uređaju i podređenom agregatoru šalje **REVOKE** (podređenom agregatoru i PREKINI, vidi ispod), briše HM2, ukupno odobreno u HM1 i red karantina, pa je `U = 0` i `H = 0`;
4. šalje ZATVORI za stari soket i pamti trenutak prekida. Niti T_roditelj signalizira da se ponovo poveže tek na prvi TICK posle isteka **KARANTIN = 2 s**.

`H = 0` je neophodno: roditelj je takođe video prekid i snagu ovog čvora će posle karantina dati drugima. Kada bi čvor nastavio da koristi svoj H, zbir u delu mreže roditelja mogao bi da pređe B roditelja.

**Zašto čvor čeka pre ponovnog povezivanja.** Čvor je postavio `U = 0`, a uređaji dublje u podstablu možda još nisu primili REVOKE. Kada bi se odmah povezao i dobio novu snagu, mogao bi da je dodeli drugima dok je stari korisnici još troše, pa bi zbir u njegovom delu mreže mogao da pređe B. Sopstvena invarijanta to ne bi pokazala, jer je U već 0. Za vreme čekanja je `H = 0`, pa čvor ništa ne odobrava, a nove zahteve odbija (BEZ_RODITELJA). Zato sme odmah da obriše i red karantina: svaki iznos u njemu upisan je pre prekida, pa je do ponovnog povezivanja prošlo bar 2 s. Važe iste pretpostavke kao za karantin (vidi Ograničenje).

**Ponovno povezivanje:** Pri startu odmah, a posle prekida na signal od T_obrada, T_roditelj pokušava `connect()` svake 1 s, sve dok ne uspe ili dok se program ne gasi. Kada uspe, stavlja REGISTER u izlazni red i predaje soket niti T_io (red novih soketa + buđenje). T_io stavlja PARENT_UP u ulazni red pre nego što počne da čita tu vezu, pa T_obrada uvek vidi PARENT_UP pre prve poruke sa nje. Pošto je REGISTER u izlaznom redu pre predaje soketa, roditelj uvek prvo vidi REGISTER.

PARENT_UP znači samo da je veza uspostavljena. T_obrada je smatra **aktivnom tek kada na njoj primi uspešan REGISTER_ACK** i zapamti `parent_id`; do tada ne šalje POWER_REQ, RELEASE ni STATUS. Čvor kreće od `H = 0`, `R = 0`, a uređaji ponovo traže snagu. Dok nema aktivne veze, zahtevi koji ne staju u H odmah se odbijaju (BEZ_RODITELJA).

Čekanje od 2 s važi posle svakog PARENT_DOWN, pa i kada roditelj odbije vezu zbog duplog ID-ja. Zato se odbijen čvor ne povezuje u krug bez pauze. Odbijanje može biti i prolazno: dete se vratilo pre nego što je roditelj primetio prekid stare veze.

**REVOKE podređenom agregatoru uvek prati prekid veze.** Roditelj mu pošalje REVOKE, pa PREKINI. Na živoj vezi bi se sa REVOKE mogle mimoići poruke koje je dete već poslalo: upit koji bi roditelj kasnije odobrio, a dete ga više nema u HM3, ili `RELEASE(0, x)` za dodelu koju je roditelj već sveo na 0. Zato roditelj:

- dodelu tog deteta svodi na 0 i vezu označi kao opozvanu;
- sve dalje poruke sa opozvane veze odbacuje, osim DISCONNECT, na koji šalje ZATVORI (u karantin nema šta da ide, jer je dodela već 0);
- opozvanu vezu ne računa pri proveri duplog ID-ja, pa dete može odmah ponovo da se prijavi. Isto važi za svaku vezu kojoj je poslat PREKINI, na primer zbog greške protokola.

Podređeni agregator na REVOKE radi korake 1–3 i vezu više ne smatra aktivnom, a na PARENT_DOWN koji sledi radi korak 4, pa se posle 2 s ponovo povezuje. Ako REVOKE ne stigne pre prekida, PARENT_DOWN pokreće sva četiri koraka, pa je ishod isti. Zakasnele poruke stare veze prepoznaju se po identitetu veze i odbacuju. Tako se poništavanje spušta niz celo podstablo.

**Uređaj koji primi REVOKE** ostaje povezan i smatra da više nema snagu. Ako posle toga ipak pošalje RELEASE, agregator ga ignoriše jer `req_id` više nije u HM2.

**Veza sa podređenim agregatorom pukne** (posmatrano od roditelja). Roditelj radi korak 5 iz Obrade zahteva: briše zahteve tog deteta iz liste čekanja, a ukupno odobreno detetu ostaje u U još **KARANTIN = 2 s**, pa se tek onda oslobađa. Uređaji ispod tog agregatora:

- ako je proces podređenog agregatora živ, a pukla je samo veza, on to vidi kao prekid veze ka roditelju (gore). Svojim uređajima i podređenim agregatorima šalje REVOKE, a oni ponovo traže snagu kada se on ponovo poveže;
- ako je proces podređenog agregatora pao, uređajima ispod njega pucaju veze. Uređaj bez veze smatra da više nema snagu, a simulator to broji kao prekinut zahtev.

Karantin postoji zato što poništavanje niz podstablo traje (otkrivanje prekida pa po jedan nivo za REVOKE). Dok traje, uređaji ispod još misle da imaju snagu, pa roditelj tu snagu ne sme odmah da da drugima. 2 s je mnogo duže od toga i za desetak nivoa.

**Ograničenje.** Roditelj nema potvrdu da je celo podstablo prestalo da koristi snagu, jer takva poruka ne postoji u protokolu. Pravilo zato važi dok se opoziv spusti do uređaja za manje od 2 s, a to počiva na dve pretpostavke:

1. **Prekid veze se otkriva odmah na obe strane.** To važi kada se proces ugasi ili padne, jer tada Windows zatvara njegove sokete. Ne mora da važi kada nestane mreža ili se računar ugasi. Opasno je samo kada dete prekid primeti kasnije od roditelja, jer dotle koristi snagu koju je roditelj već oslobodio.
2. **Uređaji i podređeni agregatori redovno čitaju svoje poruke.** REVOKE za klijenta koji ne čita (npr. zamrznut proces) čeka u izlaznom baferu, a takav klijent se odvaja tek posle 5 s (vidi Slanje bez blokiranja), dakle posle isteka karantina. Duži karantin to ne bi rešio, jer klijent ne vidi REVOKE dok ponovo ne počne da čita.

Ako neka od njih ne važi, moguće je privremeno preklapanje odobrenja. To se meri u testu i navodi u dokumentaciji. Ograničeno trajanje odobrenja, posle kog uređaj sam prestaje da koristi snagu, je potencijalno unapređenje.

**Zašto se ne čeka potvrda deteta.** Posle pada deteta potvrda nikad ne bi stigla, pa bi njegova snaga ostala trajno zauzeta. Bila bi potrebna i nova poruka u protokolu.

Isto pravilo karantina važi za prekid veze sa uređajem i za Izvor kada pukne veza sa korenom. T_prijem u Izvoru posle prekida ponovo čeka `accept()`.

## Strukture podataka

Sve strukture se implementiraju samostalno, bez STL-a. Svaka ima svoje testove. Zajednički kod je u dve statičke biblioteke: **Common** (strukture podataka, zajednički tipovi i konstante) i **Network** (rad sa soketima, protokol, mrežne niti i red novih soketa).

| Struktura | Gde se koristi | Zašto |
| --- | --- | --- |
| Kružni bafer bajtova (fiksni) | jedan po vezi, u T_io | od TCP toka pravi cele poruke |
| Proširivi kružni bafer kao blokirajući red | ulazni red, izlazni red | producer/consumer između niti |
| Red novih soketa (FIFO) | jedan po T_io niti | T_accept i T_roditelj preko njega predaju nove veze; štiti ga CRITICAL_SECTION |
| Proširivi bajt bafer | jedan po vezi, u T_send | bajtovi koje soket još nije primio |
| HashMap `socket → klijent` (HM1) | T_obrada | nalaženje klijenta i ukupno odobreno za čišćenje pri prekidu veze |
| HashMap `(klijent, req_id) → odobreno` (HM2) | T_obrada | RELEASE u O(1) i provera iznosa |
| HashMap `up_req_id → upit naviše` (HM3) | T_obrada | spajanje odgovora roditelja sa upitom; čuva rok i oznaku „istekao“ |
| Lista čekanja (dvostruko spregnuta, FIFO) | T_obrada | zahtevi koji čekaju roditelja, uz zbir W; zahtev kome istekne rok vadi se iz sredine u O(1) |
| Red karantina (FIFO) | T_obrada | snaga prekinutih veza; svi imaju isti karantin, pa je red sortiran po roku |
| HashMap `id → čvor` | Izvor | brzo nalaženje čvora po id-ju |
| Stablo čvorova (prvo dete, sledeći brat) | Izvor | ispis stanja celog stabla po hijerarhiji |

## Niti i sinhronizacija

| Nit | Broj | Zadatak | Deli sa drugim nitima |
| --- | --- | --- | --- |
| T_accept | 1 | `accept()`, predaja soketa niti T_io, buđenje T_io | red novih soketa (CS) |
| T_roditelj | 1 | `connect()` ka roditelju pri startu i posle prekida, svakih 1 s | red novih soketa (CS), izlazni red |
| T_io | k = ⌈broj veza / 63⌉ | `select()`, `recv()`, sastavljanje poruka, soket za buđenje | ulazni red |
| T_tajmer | 1 | TICK na 100 ms | ulazni red |
| T_obrada | 1 | sve odluke, stanje, hash mape, lista čekanja, karantin | ulazni i izlazni red |
| T_send | 1 | neblokirajući `send()` iz izlaznog reda, izlazni bafer po vezi, `closesocket()` | izlazni red |
| T_prijem (Izvor) | 1 | `select()` sa timeout-om: čekanje korena, prijem, odobravanje, karantin, upis STATUS-a | HashMap i stablo (CS) |
| T_ispis (Izvor) | 1 | ispis stabla | HashMap i stablo (CS) |
| T_uredjaj (simulator) | N | slanje zahteva, merenje kašnjenja | ništa; svaka nit vodi svoju statistiku |

Redovi su zaštićeni sa `CRITICAL_SECTION` i dve `CONDITION_VARIABLE` (nije prazan / nije pun). Ostale strukture agregatora koristi samo T_obrada, pa nemaju lock.

**`select()` na Windows-u** radi sa najviše 64 soketa (`FD_SETSIZE`). Za stress test sa 100 uređaja koristi se više T_io niti, do 63 soketa po niti, jer je 64. mesto soket za buđenje (može i `#define FD_SETSIZE` pre `winsock2.h`). Na svim soketima uključen je `TCP_NODELAY`, da Nagle algoritam ne kvari merenje kašnjenja do korena.

**Buđenje T_io.** Svaka T_io nit pored svojih veza prati i jedan UDP soket za buđenje, vezan na 127.0.0.1. Kada T_accept ili T_roditelj stavi novi soket u red novih soketa, pošalje jedan bajt (`sendto`) na soket za buđenje te T_io niti. `select()` se odmah vraća, T_io isprazni soket za buđenje i preuzme nove sokete. Bez buđenja bi nova veza čekala do 100 ms (timeout `select()`). To bi bilo prihvatljivo, jer se veze otvaraju na početku i ne ulaze u merenje kašnjenja, ali isti mehanizam treba i za brzo gašenje, pa ga koristimo i ovde.

**Slanje bez blokiranja.** Svi soketi su neblokirajući, pa i `send()` u T_send. T_send uzima poruke iz izlaznog reda i dopisuje ih u **izlazni bafer te veze**. Zatim za svaku vezu sa neposlatim bajtovima poziva `send()` koliko soket primi. Ako `send()` vrati `WSAEWOULDBLOCK` ili pošalje samo deo, ostatak čeka u baferu, a T_send prelazi na sledeću vezu. Dok ima neposlatih bajtova, T_send čeka na `select()` sa `writefds` (samo te veze) najviše 10 ms, pa ponovo proverava izlazni red. Tako spor klijent zadržava samo svoje poruke.

Ako izlazni bafer jedne veze pređe 64 KB ili se ne isprazni 5 s, klijent je prespor: T_send pozove `shutdown(s, SD_BOTH)` i probudi T_io niti preko njihovih UDP soketa. Lokalni `shutdown()` na Windows-u ne budi `select()` u drugoj niti, pa probuđena T_io pokuša `recv()` na svim svojim vezama. Na prekinutoj dobije `WSAESHUTDOWN` i ide uobičajeni put prekida veze. `SO_SNDTIMEO` (timeout na blokirajućem `send()`) nije izabran. Spor klijent bi i dalje zaustavljao ostale do isteka timeout-a, a prema dokumentaciji WinSock-a soket posle isteka timeout-a ostaje u neodređenom stanju i ne sme dalje da se koristi.

**Ko zatvara soket.** T_io kod prekida veze samo izbaci soket iz svog skupa i stavi DISCONNECT u ulazni red. T_obrada očisti stanje te veze i stavi ZATVORI u izlazni red, a T_send tada odbaci njen izlazni bafer i pozove `closesocket()`. Do tada handle ostaje otvoren, pa ga Windows ne može dodeliti novoj vezi dok stari zapis u HM1 postoji.

## Uredno gašenje (graceful shutdown)

1. Na `q` ili Ctrl+C glavna nit postavlja zajednički stop event i zatvara listen soket, pa `accept()` vraća grešku i T_accept izlazi. T_roditelj vidi stop event i izlazi.
2. T_tajmer vidi stop event i izlazi. U ulazni red se stavlja poruka SHUTDOWN.
3. T_obrada na SHUTDOWN odbija sve zahteve iz liste čekanja (razlog GASENJE), svim klijentima šalje REVOKE, zatvara izlazni red i izlazi. H se ne vraća porukom: roditelj ga oslobađa posle karantina, kada vidi prekid veze. Da se vraća odmah, roditelj bi mogao da ga dodeli drugima dok uređaji ispod još misle da imaju snagu.
4. T_send pokuša da isprazni izlazni red i izlazne bafere (najviše 1 s, pa odustaje) i izlazi.
5. Glavna nit probudi svaku T_io preko njenog soketa za buđenje. T_io vidi stop event, zatvara sokete i izlazi.
6. Glavna nit čeka sve niti (`WaitForMultipleObjects`), zatvara handle-ove, oslobađa sve strukture i poziva `WSACleanup()`.

Koraci 1–6 opisuju Agregator. Ostala dva programa gase se na isti način, na `q` ili Ctrl+C preko stop event-a:

- **Izvor:** T_prijem proverava stop event posle svakog povratka iz `select()` (timeout najviše 100 ms), zatvara listen soket i vezu sa korenom i izlazi. Koren to vidi kao prekid veze ka roditelju. T_ispis između dva ispisa čeka na stop event sa timeout-om, a ne u `Sleep()`, pa izlazi odmah. Glavna nit čeka obe niti, zatvara handle-ove, oslobađa hash mapu, stablo i `CRITICAL_SECTION` i poziva `WSACleanup()`.
- **Potrošač:** niti T_uredjaj ne šalju nove zahteve, prekidaju čekanje odgovora (`select()` sa timeout-om najviše 100 ms), zatvaraju svoje sokete i izlaze. Glavna nit ih čeka u grupama do 64, jer `WaitForMultipleObjects` ne prima više handle-ova odjednom, a uređaja je 100. Zatim spaja statistiku, oslobađa memoriju i poziva `WSACleanup()`. Kada se test završi sam, uređaji pre izlaska šalju RELEASE za snagu koju drže.

Curenje memorije i handle-ova proverava se alatom UMDH (snimak pre i posle stress testa) i brojačima Handle Count i Thread Count u perfmon-u.

## Testiranje

- **Mali broj zahteva:** odobrenje iz lokalnog H, zahtev koji ide do roditelja, odbijanje kada je `U + r > B`, RELEASE, vraćanje viška, timeout kad roditelj ne odgovara, prekid veze uređaja bez RELEASE.
- **Prekidi i rokovi:** gašenje regiona usred rada (uređaji ispod dobijaju REVOKE, koren oslobađa snagu tek posle karantina, B se nijednom ne pređe, region se ponovo poveže); prekid veze region – koren dok podregion drži ceo budžet regiona (zbir se računa iz evidencije uređaja, jer se U regiona vraća na 0, i ne sme preći B regiona); rok po dubini (stablo sa 4 nivoa i Izvor koji namerno kasni sa odgovorom: odbijanje stiže na svaki nivo pre nego što taj nivo odustane); spor klijent (simulator koji prestane da čita: ostali dobijaju odgovore normalno, a spor klijent se posle 5 s odvaja; zbir iz evidencije uređaja se ovde ne proverava, jer klijent koji ne čita ne ispunjava pretpostavku karantina).
- **Stress test 1:** ~10.000 zahteva iz 100 uređaja istovremeno (sve niti uređaja kreću na isti event). Prolazi ako invarijanta nijednom nije narušena (provera posle svake operacije u T_obrada), ako je broj odobrenih plus odbijenih jednak broju poslatih zahteva i ako na kraju, kada uređaji vrate svu snagu i obrada se smiri, na svakom čvoru važi R = W = 0, a U je jednako zbiru H njegovih podređenih agregatora. Zato je U = 0 na čvorovima bez podređenih agregatora, a H može da ostane kao rezerva (prag viška). Uz to `H − U` nije veće od praga viška, a kod Izvora je dodela korenu jednaka H korena. Ako su se uređaji na kraju odjavili prekidom veze, a ne porukom RELEASE, provera se radi tek posle isteka karantina.
- **Stress test 2:** vreme odobravanja kada zahtev mora do korena. Odvojeno se mere dva slučaja:
  - **odobrava koren:** koren pre merenja ima rezervu dovoljnu za sve istovremene zahteve i prag viška 100% (`--prag-viska 100`), pa je ne vraća Izvoru. Rezerva se pravi tako što uređaji pre merenja zatraže i otpuste snagu. Niži nivoi nemaju rezervu i prag im je 0;
  - **odobrava Izvor:** ni koren nema rezervu, a prag je 0 na svim nivoima, pa zahtev prolazi kroz koren do Izvora.

  Prag 0 je potreban jer bi sa podrazumevanih 30% snaga posle RELEASE ostajala u H nižih nivoa, pa bi sledeći zahtev bio odobren lokalno. I sa pragom 0 zahtev može biti pokriven snagom koja se upravo oslobodila ili ranijim upitom. Zato se svaki odobren zahtev svrstava prema logovima čvorova: odobren lokalno, na korenu ili preko Izvora. Kašnjenje se meri sa `QueryPerformanceCounter` i grupiše po tom slučaju i po dubini (p50, p95, p99, max).
- **Tokom testova se prate:** CPU, memorija, mrežno opterećenje (`TCPv4\Segments/sec`, jer se saobraćaj preko 127.0.0.1 ne vidi na mrežnoj kartici), broj niti i broj context switch-eva u sekundi.

## Izmene u odnosu na prethodnu verziju

| Prethodno | Sada | Razlog |
| --- | --- | --- |
| Thread pool W1…Wn + CS samo nad stanjem | jedna nit T_obrada | pool se ionako serijalizuje na CS; HM1/HM2 nisu bile zaštićene; gubio se redosled poruka |
| „Stanje budžeta“ bez definicije | B, H, U, R, W i invarijanta | da se može pokazati da se budžet nikad ne prelazi, uključujući upite koji su na putu |
| samo HM `req_id → zahtev na čekanju` | lista čekanja + HM3 za upite naviše | jasno je ko je sledeći kad se snaga oslobodi |
| nije bilo evidencije odobrenja | HM2 + ukupno odobreno u HM1 | RELEASE i prekid veze vraćaju tačan iznos |
| bez rokova | T_tajmer + TICK | uređaj ne čeka zauvek, R se ne „zaglavi“ |
| T_status čita stanje iz druge niti | T_tajmer samo šalje TICK | nema čitanja stanja bez lock-a |
| jedan T_io | T_io × k | ograničenje `select()` na 64 soketa |
| Izvor: samo HashMap STATUS-a | HashMap + stablo, STATUS nosi `parent_id` | ispis stanja celog stabla po hijerarhiji |
| crtan samo koren (veza ka Izvoru) | opšti čvor „Roditelj“ | isti dijagram važi za svaki agregator |
| implicitno „cela poruka“ | kružni bafer po vezi | TCP šalje tok bajtova |

## Dopune po primedbama asistenta (11.12.2026)

| # | Primedba | Rešenje | Odeljak |
| --- | --- | --- | --- |
| 1 | format poruka nije definisan | zaglavlje `tip` + `duzina` (uint16, uint16), polja svake poruke sa veličinama, network byte order, serijalizacija polje po polje | Format poruka |
| 2 | rok upita ne zavisi od dubine | `rok_ms` se nosi u POWER_REQ i na svakom nivou smanjuje za MARGINA (300 ms) | Rokovi po dubini stabla |
| 3 | prekid veze ka roditelju | R = 0, lista čekanja odbijena, H = 0 i REVOKE celom podstablu; T_roditelj se ponovo povezuje svake 1 s | Prekid veze |
| 4 | blokirajući `send()` | neblokirajući `send()` + izlazni bafer po vezi; prespor klijent se odvaja | Niti i sinhronizacija |
| 5 | nova veza čeka timeout `select()` | UDP soket za buđenje po T_io niti | Niti i sinhronizacija |
| 6 | uređaji ispod podređenog agregatora | podstablo dobija REVOKE (ili gubi vezu), a roditelj snagu oslobađa tek posle karantina od 2 s | Prekid veze |

## Usklađivanje sa podelom rada (18.12.2026)

| # | Tema | Pravilo | Odeljak |
| --- | --- | --- | --- |
| 1 | poruke koje se mimoiđu sa REVOKE | REVOKE podređenom agregatoru prati PREKINI; dete se ponovo prijavljuje, a poruke stare veze se odbacuju | Prekid veze |
| 2 | karantin | snaga se oslobađa automatski posle 2 s; pretpostavke i ograničenje su navedeni | Prekid veze |
| 3 | početak rada sa roditeljem | veza je aktivna tek posle uspešnog REGISTER_ACK | Prekid veze |
| 4 | ko šalje PARENT_UP | T_io, pre čitanja nove veze | Prekid veze |
| 5 | dupli ID | roditelj prekida novu vezu sa PREKINI; dete pokušava ponovo posle 2 s | Format poruka, Prekid veze |
| 6 | rok upita naviše | upit se šalje samo ako je preostalo bar 2 · MARGINA; rok se računa od prijema cele poruke i proverava i pre svakog odobrenja | Rokovi po dubini stabla, Obrada zahteva |
| 7 | Izvor | T_prijem čeka na `select()` sa timeout-om | Kratak opis |
| 8 | budžet posle gubitka roditelja | čvor se ponovo povezuje tek posle KARANTIN (2 s), da stari korisnici u podstablu prestanu da troše pre novih odobrenja | Prekid veze |
| 9 | stress test 2 | odvojeno se mere odobrenje na korenu i odobrenje preko Izvora; niži nivoi imaju prag viška 0 | Testiranje |
| 10 | čvor bez STATUS-a | posle 3 s ispisuje se kao „nedostupan“ | Kratak opis |
| 11 | gašenje Izvora i Potrošača | opisano uz gašenje Agregatora | Uredno gašenje |
| 12 | strukture i biblioteke | dodat red novih soketa i podela na Common i Network | Strukture podataka |
| 13 | kraj stress testa 1 | `R = W = 0`, a U agregatora je jednako zbiru H njegovih podređenih agregatora; `U = 0` svuda samo uz prag viška 0 | Testiranje |
| 14 | uređaj koji ne čita poruke | ne vidi REVOKE, pa je izvan garancije karantina; duži karantin to ne bi rešio, pa ostaje 2 s | Prekid veze |
