# Skripte za merenja (T1, T2, T3, T4-K, T4-Z)

Pomoćne skripte koje pokreću prave programe, šalju im `q`, Enter i Ctrl+C, mere i proveravaju
rezultate. Koriste se samo za testiranje; nisu deo rešenja. Rezultati merenja opisani su u
`Dokumentacija/4_rezultati_testiranja.md`, a sirovi fajlovi su u `Dokumentacija/rezultati/`.

## Priprema

1. Izgraditi programe (Visual Studio ili `alati/build_mingw.sh`).
2. Izgraditi pomoćni program za konzolu, koji pokreće program u novoj skrivenoj konzoli i šalje
   mu tastere:

   ```
   g++ -O1 -o konzola.exe konzola.cpp
   ```

   `konzola start LOG EXE ARGUMENTI...` ispisuje PID, a `konzola q|enter|ctrlc PID` šalje taster
   ili Ctrl+C u konzolu tog procesa.
3. Python 3 (bez dodatnih paketa).

## Pokretanje

Svi argumenti su apsolutne putanje u Windows obliku (`C:\...`). `t2.py` i `t4z.py` ne koriste
`konzola.exe`: programe gase sa Ctrl+Break, jer ih pokreću u sopstvenoj grupi procesa. `t2_obrada.py`
samo čita rezultate. `t2.py` završava sa kodom 1 ako neki program nije izašao sa 0, ako ima
prekršaja ili ako `Putanje.exe` ne potvrdi kriterijum.

Konačni T2 je tri puta pokrenut `t2.py` (krugovi 1, 2 i 3), pa jednom `t2_obrada.py IZLAZ 1 2 3`.
T4-Z je `t4z.py` za `uredno` i `nasilno` sa 1000, 5000 i 10000 ms, po tri puta.

| Skripta | Komanda | Šta radi |
|-|-|-|
| `t1.py` | `python t1.py BIN KONZOLA IZLAZ PRAG POKRETANJE` | stress test 1: celo stablo, 100 uređaja po 100 zahteva na dve grane, brojači (`typeperf`) i sve provere iz PODELA_RADA T1; ispisuje `[DA]`/`[NE]` za svaki uslov |
| `t3.py` | `python t3.py BIN KONZOLA UMDH IZLAZ a\|b\|p [CIKLUSA]` | T3: UMDH snimci istog procesa pre i posle ponovljenog opterećenja (`a` Izvor i Region 1, `b` koren, `p` Potrošač); uz promenljivu `T3_BEZ_UMDH=1` meri samo memoriju, handle-ove i niti |
| `t4k.py` | `python t4k.py BIN KONZOLA IZLAZ k1\|k2\|k3 POKRETANJE` | mali scenariji T4-K1, T4-K2 i T4-K3 |
| `t2.py` | `python t2.py BIN IZLAZ KRUG [SLUCAJEVI]` | stress test 2, jedan krug: za slučajeve `lokalno`, `koren` i `izvor` pravi početno stanje, meri jedan uređaj po grani, pa 10 i 100 uređaja na obe grane, uz brojače (`typeperf`), i pokreće `Putanje.exe`; rezultati u `IZLAZ\krugKRUG` |
| `t2_obrada.py` | `python t2_obrada.py IZLAZ KRUG [KRUG ...]` | obrada T2 za više krugova: grupe i percentili izračunati nezavisno od `Putanje.exe` i upoređeni sa njim, kriterijum broja uzoraka i proseci brojača |
| `t4z.py` | `python t4z.py BIN IZLAZ uredno\|nasilno NECITANJE_MS [OZNAKA] [PORT]` | T4-Z: Region 1 se ugasi dok njegov uređaj drži svih 100 kW i ne čita poruke; meri kada Region 2 dobija snagu i koliko traje preklapanje |

Za UMDH (`t3.py` bez `T3_BEZ_UMDH`) potrebni su Debugging Tools for Windows (Windows SDK) i
baza stekova alokacija, koja se uključuje iz administratorske konzole pre merenja i isključuje
posle:

```
gflags /i Agregator.exe +ust
gflags /i Izvor.exe +ust
gflags /i Potrosac.exe +ust
```

Isključivanje je isto, sa `-ust`. Dok je baza uključena, procesi troše više memorije, pa
brojače za izveštaj treba meriti bez nje.
