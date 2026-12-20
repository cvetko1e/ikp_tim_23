# 5. Zaključak

> Nacrt zajedničkog poglavlja (D5). Aleksa ga pregleda i dopunjuje svojim delom.

Napravljen je sistem od tri programa koji raspoređuje snagu u stablu agregatora proizvoljne
dubine, uz osnovni zahtev da zbir odobrene snage u delu mreže nikad ne pređe budžet tog dela.
Zahtev je ispunjen konstrukcijom, a ne proverom posle: jedina nit koja menja stanje budžeta je
T_obrada, odluke se donose jedna po jedna iz ulaznog reda, upit naviše traži samo deficit, a
odobrenje podređenom agregatoru ulazi i u U roditelja i u H deteta. Invarijanta se proverava
posle svakog događaja i ni u jednom testu nije narušena.

Mrežni deo je odvojen od odlučivanja i ne blokira: T_io niti preko `select()` primaju poruke od
do 1008 veza, a jedna T_send šalje neblokirajuće, preko izlaznog bafera svake veze, pa klijent
koji ne čita zadržava samo sebe i posle 5 s ili 64 KB zaostatka biva odvojen. Prekidi veza,
ponovno povezivanje i dupli ID rešeni su jednim pravilom za sve nivoe: veza je aktivna tek posle
REGISTER_ACK, stari događaji se prepoznaju po identitetu veze, a snaga prekinute veze se
oslobađa tek posle karantina od 2 s, dok se opoziv spušta niz podstablo.

Testiranje to potvrđuje:

- **Stress test 1:** 10.000 zahteva iz 100 uređaja istovremeno, na dve grane stabla, šest puta
  (prag viška 30% i 0%). Svaki zahtev je dobio tačno jedan odgovor, svaki zahtev preko budžeta
  ulaznog agregatora je odbijen, nijedan čvor nije imao prekršaj budžeta, a završno stanje
  stabla ispunjava dogovoreni kriterijum (R = W = 0, U = zbir H dece; uz prag 0 sav višak je
  vraćen Izvoru). Nezavisna provera iz evidencije uređaja (CSV Potrošača, od prijema odobrenja
  do RELEASE) potvrđuje da budžet nije pređen ni sa strane uređaja: najveća istovremena
  potrošnja je 249,99 od 250 kW na Regionu 1 i 24,99 od 25 kW na Podregionu.
- **Stress test 2:** vreme od slanja zahteva do odobrenja, odvojeno za odobrenje na ulaznom
  agregatoru, na korenu i preko Izvora, sa Regiona 1 i sa Podregiona. Bez opterećenja p99 je
  0,24–0,25 ms za ulazni agregator, 0,50–0,75 ms za koren i 0,68–0,91 ms za Izvor; pod
  opterećenjem od 100 uređaja po 100 zahteva p99 ostaje ispod 2 ms u svim grupama.
- **T3:** UMDH snimci istog procesa pre i posle ponovljenog opterećenja, prekida i ponovnog
  povezivanja ne pokazuju curenje u kodu projekta; broj handle-ova je isti, a sve niti i procesi
  se završavaju sami na `q` ili Ctrl+C.
- **Mali scenariji (T4):** svi urađeni scenariji prolaze, uključujući dupli ID, poruku pre
  potvrde, pad korena ili Izvora pod opterećenjem i sporog klijenta.
- **Jedinični testovi:** 303 testa svih struktura i modula prolaze.

Poznato ograničenje je navedeno u dizajnu i izmereno (T4-Z): karantin od 2 s štiti budžet samo
dok se prekid otkriva odmah i dok klijenti čitaju svoje poruke. Kada uređaj opoziv vidi tek
posle 4,5 ili 9,5 s, dva uređaja zajedno koriste snagu 2,5, odnosno 7,5 s, a koren to ne može da
primeti, jer je njegova evidencija ispravna. Rešenje je prva tačka u potencijalnim
unapređenjima.
