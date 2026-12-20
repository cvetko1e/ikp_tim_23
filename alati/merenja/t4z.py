# T4-Z: kada je snaga ugasenog Regiona 1 ponovo raspoloziva i da li se odobrenja vremenski preklapaju
# (pomocna skripta).
# Upotreba: python -I t4z.py BIN IZLAZ uredno|nasilno NECITANJE_MS [OZNAKA] [PORT]
#   BIN           folder sa Izvor.exe, Agregator.exe i Potrosac.exe
#   IZLAZ         folder za logove, tragove i CSV (prefiks NACIN_NECITANJE_OZNAKA_)
#   NECITANJE_MS  koliko dugo uredjaj A ne cita poruke (--spor-ms); u merenju 1000, 5000 i 10000
#   PORT          port Izvora, podrazumevano 7500; agregator i je na PORT + i
#
# Stablo: Izvor (1.000 kW) -> koren (ID 1) -> Region 1 (ID 2) i Region 2 (ID 3), svi agregatori sa
# budzetom 100 kW i pragom viska 0. Uredjaj A na Regionu 1 drzi svih 100 kW i ne cita poruke (--spor).
# Region 1 se zatim ugasi uredno (Ctrl+Break) ili nasilno (TerminateProcess), a uredjaj B na Regionu 2
# trazi 100 kW dok ih ne dobije. Ispisuje jedan red: kada je A zaista prestao da koristi snagu, kada je B
# dobio odobrenje (koren i uredjaj), trajanje preklapanja i broj prekrsaja na korenu. Vremena su u ms
# od trenutka gasenja Regiona 1.
import csv, ctypes, os, re, signal, subprocess, sys, time

G = ctypes.windll.kernel32.GetTickCount64
G.restype = ctypes.c_uint64
BIN, IZLAZ, NACIN, MS = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4])
OZNAKA = sys.argv[5] if len(sys.argv) > 5 else "1"
P = int(sys.argv[6]) if len(sys.argv) > 6 else 7500
if NACIN not in ("uredno", "nasilno"):
    raise SystemExit("NACIN mora biti uredno ili nasilno")
E = os.path.join(BIN, "")
os.makedirs(IZLAZ, exist_ok=True)
D = os.path.join(IZLAZ, f"{NACIN}_{MS}_{OZNAKA}_")
N = subprocess.DEVNULL
CG = subprocess.CREATE_NEW_PROCESS_GROUP
procesi = {}


def pokreni(ime, *argumenti):
    procesi[ime] = subprocess.Popen(argumenti, stdin=N, stdout=open(D + ime + ".txt", "w"),
                                    stderr=subprocess.STDOUT, creationflags=CG)


def agregator(i, roditelj):
    pokreni(f"a{i}", E + "Agregator.exe", "--id", str(i), "--port", str(P + i), "--budzet", "100",
            "--roditelj", f"127.0.0.1:{P + roditelj}", "--prag-viska", "0", "--trag", f"{D}trag{i}.csv")


def uredjaj(csv_ime, agregator_id, prvi_id, *dodatno):
    return [E + "Potrosac.exe", "--agregator", f"127.0.0.1:{P + agregator_id}", "--prvi-id", str(prvi_id),
            "--snaga", "100", "--csv", f"{D}{csv_ime}.csv", *dodatno]


def ucitaj(csv_ime):
    return list(csv.DictReader(open(f"{D}{csv_ime}.csv")))


try:
    pokreni("izvor", E + "Izvor.exe", "--port", str(P), "--ukupno", "1000")
    time.sleep(0.5)
    agregator(1, 0)
    time.sleep(0.6)
    agregator(2, 1)
    agregator(3, 1)
    time.sleep(1.5)
    pokreni("A", *uredjaj("A", 2, 1000, "--spor", "--spor-ms", str(MS), "--zadrzavanje-ms", "60000"))
    time.sleep(0.6)

    t0 = G()
    if NACIN == "uredno":
        procesi["a2"].send_signal(signal.CTRL_BREAK_EVENT)
    else:
        procesi["a2"].kill()

    # B trazi 100 kW dok ne dobije odobrenje. Prvih 10 pokusaja kratko drzi snagu; posle toga B drzi
    # snagu duze od necitanja uredjaja A, da bi se preklapanje videlo celo.
    odobren = None
    for k in range(80):
        zadrzavanje = "50" if k < 10 else "12000" if MS > 5000 else "7000" if MS > 1000 else "500"
        subprocess.run(uredjaj("B", 3, 2000 + k, "--zadrzavanje-ms", zadrzavanje), stdin=N, stdout=N)
        r = ucitaj("B")[0]
        if r["ishod"] == "ODOBREN":
            odobren = r
            break
        time.sleep(0.03)
    if odobren is None:
        raise SystemExit("B nije dobio snagu ni posle 80 pokusaja")

    procesi["A"].wait(40)
    a = ucitaj("A")[0]
    procesi.pop("A")
    procesi.pop("a2").wait(15)
    for ime in ("a3", "a1", "izvor"):
        procesi[ime].send_signal(signal.CTRL_BREAK_EVENT)
        procesi.pop(ime).wait(15)

    kraj_a, odobreno_b, kraj_b = int(a["kraj_ms"]), int(odobren["odgovor_ms"]), int(odobren["kraj_ms"])
    koren = [int(r["vreme_ms"]) - t0 for r in csv.DictReader(open(f"{D}trag1.csv"))
             if r["odluka"] == "odobreno" and r["posiljalac"] == "3"][0]
    prekrsaji = re.search(r"Prekrsaja: (\d+)", open(D + "a1.txt").read())[1]
    print(f"{NACIN},{MS},{OZNAKA},A kraj {kraj_a - t0},B odobren {odobreno_b - t0},koren odobrio {koren},"
          f"B kraj {kraj_b - t0},preklapanje {max(0, min(kraj_a, kraj_b) - odobreno_b)},opozvan {a['opozvan']},"
          f"ishod A {a['ishod']},odbijenih proba {k},prekrsaja korena {prekrsaji}", flush=True)
finally:
    for x in procesi.values():
        if x.poll() is None:
            x.kill()
