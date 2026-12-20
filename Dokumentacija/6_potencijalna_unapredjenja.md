# 6. Potencijalna unapređenja

> Nacrt zajedničkog poglavlja (D5). Aleksa ga pregleda i dopunjuje.

1. **Ograničeno trajanje odobrenja (lease).** Svako odobrenje bi važilo zadato vreme, posle kog
   uređaj sam prestaje da koristi snagu ako ga ne obnovi. Tada roditelj ne bi zavisio od toga da
   li je dete videlo REVOKE, pa bi nestalo ograničenje karantina kod klijenta koji ne čita ili
   kod prekida koji se ne otkrije odmah.
2. **Otkrivanje mrtve veze.** Danas se prekid otkriva kada Windows zatvori soket (pad ili gašenje
   procesa). Periodična poruka „živ sam“ ili TCP keepalive sa kratkim intervalom otkrila bi i
   nestanak mreže ili računara, koji sada nije pokriven pretpostavkom karantina.
3. **Potvrda opoziva.** Nova poruka kojom podstablo potvrđuje da je prestalo da koristi snagu
   omogućila bi da roditelj oslobodi snagu i pre 2 s, uz zadržavanje karantina samo za slučaj
   kada potvrda ne stigne.
4. **I/O completion ports umesto `select()`.** IOCP na Windows-u uklanja ograničenje od 64 soketa
   po pozivu i potrebu za više T_io niti, i bolje se skalira na hiljade veza.
5. **Prioriteti i pravednost.** Danas se zahtevi u listi čekanja odobravaju strogo po redu
   dolaska. Prioriteti po vrsti uređaja ili ograničenje udela jednog uređaja u budžetu sprečili
   bi da jedan potrošač zauzme ceo deo mreže.
6. **Konfiguracija iz fajla i promena budžeta u radu.** Budžet i struktura stabla zadaju se
   argumentima pri pokretanju. Fajl sa opisom stabla i poruka za promenu budžeta bez gašenja
   olakšali bi rad sa većim mrežama.
7. **Bezbednost.** Protokol nema autentifikaciju ni šifrovanje: bilo ko ko može da se poveže može
   da se predstavi kao uređaj. Za rad van jednog računara potrebni su TLS i provera identiteta
   čvorova i uređaja.
8. **Prilagodljiv prag viška.** Prag vraćanja viška je danas fiksan (podrazumevano 30% B).
   Stress test 2 pokazuje da je odobrenje iz rezerve ulaznog agregatora do oko četiri puta brže
   od odobrenja preko Izvora (p50 bez opterećenja 0,14 ms prema 0,42–0,60 ms). Agregator bi
   mogao da prag menja prema skorašnjoj potražnji: da čuva veću rezervu dok zahtevi često stižu,
   a da je vraća roditelju kada potražnja opadne, pa bi snaga ostala dostupna drugim granama.
9. **Trajno beleženje i nadzor.** Stanje se danas vidi samo na konzoli Izvora i u završnom ispisu
   agregatora. Izvoz brojača (odobreno, odbijeno, kašnjenja) u performance counter-e ili u fajl
   tokom rada olakšao bi praćenje velikog sistema.
