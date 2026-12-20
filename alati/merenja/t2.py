# Stress test 2 (T2): vreme odobravanja kada odobrava ulazni agregator, koren ili Izvor (pomocna skripta).
# Upotreba: python -I t2.py BIN IZLAZ KRUG [SLUCAJEVI]
#   BIN        folder sa Izvor.exe, Agregator.exe, Potrosac.exe i Putanje.exe
#   IZLAZ      folder za rezultate; jedan krug ide u IZLAZ\krugKRUG
#   SLUCAJEVI  podrazumevano lokalno,koren,izvor
#
# Za svaki slucaj pokrece Izvor i cetiri agregatora (koren, Region 1, Region 2, Podregion), pravi pocetno
# stanje sa 100 uredjaja, pa meri jedan uredjaj po grani sa po 1.000 zahteva (izolovano), zatim 10 uredjaja
# po 1.000 i 100 uredjaja po 100 zahteva na obe grane, uz PerfMon brojace (typeperf). Na kraju gasi programe
# (Ctrl+Break) i za svako merenje pokrece Putanje.exe. Obrada svih krugova: t2_obrada.py.
# Zavrsava sa kodom 1 ako neki program nije izasao sa 0, ako ima prekrsaja ili ako Putanje.exe ne vrati 0.
import os, re, signal, subprocess, sys, time

BIN, IZLAZ, KRUG = sys.argv[1:4]
SLUCAJEVI = sys.argv[4].split(",") if len(sys.argv) > 4 else ["lokalno", "koren", "izvor"]
E = os.path.join(BIN, "")
OUT = os.path.join(IZLAZ, f"krug{KRUG}")
os.makedirs(OUT, exist_ok=True)

P = 7600                       # port Izvora; agregator i je na P + i
RODITELJ = {1: 0, 2: 1, 3: 1, 4: 3}
NAJMANJE = 500                 # kriterijum tima za 10 uredjaja: najmanje 500 uzoraka po grani u svakom krugu;
                               # isti prag vazi i za izolovana merenja, koja imaju po 1.000 uzoraka
N = subprocess.DEVNULL
CG = subprocess.CREATE_NEW_PROCESS_GROUP
BROJACI = (["\\Processor(_Total)\\% Processor Time", "\\System\\Context Switches/sec",
            "\\TCPv4\\Segments/sec", "\\Memory\\Available MBytes"]
           + [f"\\Process({p}*)\\{c}" for p in ("Izvor", "Agregator", "Potrosac")
              for c in ("ID Process", "% Processor Time", "Private Bytes", "Thread Count", "Handle Count")]
           + [f"\\Thread({p}*)\\Context Switches/sec" for p in ("Izvor", "Agregator", "Potrosac")])
procesi = []
greske = []


def slucaj(ime, prag_korena, prag_ostalih):
    d = os.path.join(OUT, f"{ime}_")
    procesi.clear()
    tragovi = [f"{d}trag{i}.csv" for i in (1, 2, 3, 4)]

    def pokreni(argumenti, log):
        procesi.append(subprocess.Popen(argumenti, stdin=N, stdout=open(d + log, "w"),
                                        stderr=subprocess.STDOUT, creationflags=CG))

    pokreni([E + "Izvor.exe", "--port", str(P), "--ukupno", "9000"], "izvor.txt")
    time.sleep(0.5)
    for i, r in RODITELJ.items():
        pokreni([E + "Agregator.exe", "--id", str(i), "--port", str(P + i), "--budzet", "9000" if i == 1 else "4000",
                 "--roditelj", f"127.0.0.1:{P + r}", "--prag-viska", str(prag_korena if i == 1 else prag_ostalih),
                 "--trag", tragovi[i - 1]], f"agregator{i}.txt")
        time.sleep(0.7)
    time.sleep(1.2)

    def prikaz():
        return [x for x in open(d + "izvor.txt").read().split("\n\n") if x.startswith("Izvor:")][-1].strip()

    def potrosac(naziv, grane, uredjaja, zahteva, zadrzavanje_ms, brojaci=False):
        a = [E + "Potrosac.exe", "--agregator", f"127.0.0.1:{P + grane[0]}"]
        if len(grane) > 1:
            a += ["--agregator2", f"127.0.0.1:{P + grane[1]}"]
        a += ["--prvi-id", "1000", "--uredjaja", str(uredjaja), "--zahteva", str(zahteva), "--snaga", "1-5",
              "--zadrzavanje-ms", str(zadrzavanje_ms)]
        if naziv:
            a += ["--csv", f"{d}{naziv}.csv"]
        q = subprocess.Popen(a, stdin=N, stdout=subprocess.PIPE, text=True)
        m = None
        if brojaci:
            time.sleep(0.2)
            m = subprocess.Popen(["typeperf", *BROJACI, "-si", "1", "-f", "CSV", "-o", f"{d}{naziv}_perfmon.csv", "-y"],
                                 stdin=N, stdout=N, stderr=N, creationflags=CG)
        izlaz = q.communicate()[0]
        if m:
            m.send_signal(signal.CTRL_BREAK_EVENT)
            m.wait(10)
        if naziv:
            open(f"{d}{naziv}.txt", "w").write(izlaz)
        if "Trajanje" not in izlaz:
            raise SystemExit("Potrosac nije zavrsio:\n" + izlaz)
        return re.search(r"Trajanje: (\d+)", izlaz)[1], "DA" if ": DA" in izlaz else "NE"

    # Pocetno stanje: 100 uredjaja po 2 zahteva ostavlja rezervu tamo gde prag viska to dozvoljava.
    potrosac(None, (2, 4), 100, 2, 300)
    time.sleep(2.4)
    print(f"#### {ime}\npocetno stanje:\n{prikaz()}", flush=True)
    r = {"izol2": potrosac("izol2", (2,), 1, 1000, 2), "izol4": potrosac("izol4", (4,), 1, 1000, 2)}
    time.sleep(0.5)
    m = subprocess.Popen(["typeperf", *[b for b in BROJACI if "Potrosac" not in b], "-si", "1", "-sc", "10",
                          "-f", "CSV", "-o", f"{d}mirno_perfmon.csv", "-y"], stdin=N, stdout=N, stderr=N)
    m.wait(30)
    r["u10"] = potrosac("u10", (2, 4), 10, 1000, 20, True)
    time.sleep(0.5)
    r["u100"] = potrosac("u100", (2, 4), 100, 100, 100, True)
    time.sleep(2.6)
    print("posle merenja:\n" + prikaz(), flush=True)

    for q in procesi[::-1]:
        q.send_signal(signal.CTRL_BREAK_EVENT)
        q.wait(15)
    prekrsaji = [re.search(r"Prekrsaja: (\d+)", open(f"{d}agregator{i}.txt").read())[1] for i in (1, 2, 3, 4)]
    print("izlazni kodovi", [q.returncode for q in procesi], "| prekrsaji", prekrsaji)
    if any(q.returncode != 0 for q in procesi) or any(x != "0" for x in prekrsaji):
        greske.append(f"{ime}: izlazni kod ili prekrsaj")

    for naziv, (trajanje, ok) in r.items():
        najmanje = str(NAJMANJE) if naziv != "u100" else "1"   # za 100 uredjaja praga nema (samo poredjenje)
        q = subprocess.run([E + "Putanje.exe", "--koren", "1", "--potrosac", f"{d}{naziv}.csv",
                            *sum([["--trag", x] for x in tragovi], []), "--cilj", ime, "--najmanje", najmanje,
                            "--izlaz", f"{d}{naziv}_putanje.csv"], capture_output=True, text=True)
        open(f"{d}{naziv}_izvestaj.txt", "w").write(q.stdout + q.stderr)
        print(f"== {ime}/{naziv}: {trajanje} ms, provera {ok}, Putanje kod {q.returncode}")
        if q.returncode != 0 or ok != "DA":
            greske.append(f"{ime}/{naziv}: Putanje kod {q.returncode}, provera Potrosaca {ok}")
        print("\n".join(l for l in q.stdout.splitlines() if re.match(r"^[24] |Cilj|  \w+ +[1-9]", l)), flush=True)


try:
    for s in SLUCAJEVI:
        # lokalno: rezerva svuda; koren: rezerva samo na korenu; izvor: bez rezerve
        slucaj(s, 0 if s == "izvor" else 100, 100 if s == "lokalno" else 0)
finally:
    for q in procesi:
        if q.poll() is None:
            q.kill()
if greske:
    print("GRESKE:\n  " + "\n  ".join(greske))
    sys.exit(1)
print("krug zavrsen bez gresaka")
