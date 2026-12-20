# Skripte za merenja (T1, T3, T4-K)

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

Svi argumenti su apsolutne putanje u Windows obliku (`C:\...`).

| Skripta | Komanda | Šta radi |
|-|-|-|
| `t1.py` | `python t1.py BIN KONZOLA IZLAZ PRAG POKRETANJE` | stress test 1: celo stablo, 100 uređaja po 100 zahteva na dve grane, brojači (`typeperf`) i sve provere iz PODELA_RADA T1; ispisuje `[DA]`/`[NE]` za svaki uslov |
| `t3.py` | `python t3.py BIN KONZOLA UMDH IZLAZ a\|b\|p [CIKLUSA]` | T3: UMDH snimci istog procesa pre i posle ponovljenog opterećenja (`a` Izvor i Region 1, `b` koren, `p` Potrošač); uz promenljivu `T3_BEZ_UMDH=1` meri samo memoriju, handle-ove i niti |
| `t4k.py` | `python t4k.py BIN KONZOLA IZLAZ k1\|k2\|k3 POKRETANJE` | mali scenariji T4-K1, T4-K2 i T4-K3 |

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
