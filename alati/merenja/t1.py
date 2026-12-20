# Stress test 1 (T1) sa pravim programima i performance counterima (pomocna skripta).
# Upotreba: python -I t1.py BIN KONZOLA OUT PRAG POKRETANJE
import csv, ctypes, os, re, subprocess, sys, time

BIN, KONZOLA, OUT, PRAG, PON = sys.argv[1:6]
OZNAKA = f"t1_prag{PRAG}_{PON}"
os.makedirs(OUT, exist_ok=True)
k32 = ctypes.WinDLL("kernel32", use_last_error=True)
k32.OpenProcess.restype = ctypes.c_void_p
k32.WaitForSingleObject.argtypes = [ctypes.c_void_p, ctypes.c_uint32]
k32.GetExitCodeProcess.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_uint32)]

BUDZET = {1: 600, 2: 250, 3: 300, 4: 25}   # kW; Podregion namerno mali, da zahtevi preko B postoje
IME = {0: "Izvor", 1: "koren", 2: "Region 1", 3: "Region 2", 4: "Podregion"}
DECA = {1: [2, 3], 2: [], 3: [4], 4: []}
P = 6800


import threading


class PROCESSENTRY32(ctypes.Structure):
    _fields_ = [("dwSize", ctypes.c_uint32), ("cntUsage", ctypes.c_uint32), ("th32ProcessID", ctypes.c_uint32),
                ("th32DefaultHeapID", ctypes.c_size_t), ("th32ModuleID", ctypes.c_uint32),
                ("cntThreads", ctypes.c_uint32), ("th32ParentProcessID", ctypes.c_uint32),
                ("pcPriClassBase", ctypes.c_long), ("dwFlags", ctypes.c_uint32), ("szExeFile", ctypes.c_char * 260)]


class PMC(ctypes.Structure):
    _fields_ = [("cb", ctypes.c_uint32), ("PageFaultCount", ctypes.c_uint32)] + \
               [(n, ctypes.c_size_t) for n in ("PeakWorkingSetSize", "WorkingSetSize", "QuotaPeakPagedPoolUsage",
                                               "QuotaPagedPoolUsage", "QuotaPeakNonPagedPoolUsage",
                                               "QuotaNonPagedPoolUsage", "PagefileUsage", "PeakPagefileUsage",
                                               "PrivateUsage")]


psapi = ctypes.WinDLL("psapi")
k32.CreateToolhelp32Snapshot.restype = ctypes.c_void_p
k32.Process32First.argtypes = [ctypes.c_void_p, ctypes.POINTER(PROCESSENTRY32)]
k32.Process32Next.argtypes = [ctypes.c_void_p, ctypes.POINTER(PROCESSENTRY32)]
k32.GetProcessTimes.argtypes = [ctypes.c_void_p] + [ctypes.POINTER(ctypes.c_uint64)] * 4
k32.GetProcessHandleCount.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_uint32)]
psapi.GetProcessMemoryInfo.argtypes = [ctypes.c_void_p, ctypes.POINTER(PMC), ctypes.c_uint32]
NCPU = os.cpu_count()


def niti_po_pid():
    snap = k32.CreateToolhelp32Snapshot(2, 0)
    e = PROCESSENTRY32()
    e.dwSize = ctypes.sizeof(e)
    out = {}
    ok = k32.Process32First(snap, ctypes.byref(e))
    while ok:
        out[e.th32ProcessID] = e.cntThreads
        ok = k32.Process32Next(snap, ctypes.byref(e))
    k32.CloseHandle(ctypes.c_void_p(snap))
    return out


class Uzorkovac(threading.Thread):
    """Na svakih 250 ms: CPU %, privatna memorija, niti i handle-ovi za svaki proces."""
    def __init__(self, procesi, putanja):
        super().__init__(daemon=True)
        self.procesi, self.putanja, self.kraj = procesi, putanja, threading.Event()
        self.redovi = []

    def run(self):
        pre = {}
        t0 = time.perf_counter()
        while not self.kraj.is_set():
            niti = niti_po_pid()
            sada = time.perf_counter()
            for p in self.procesi:
                if p.ceka(0) is not None:
                    continue
                a, b, k, u = (ctypes.c_uint64() for _ in range(4))
                k32.GetProcessTimes(p.h, a, b, k, u)
                cpu = k.value + u.value
                pmc = PMC()
                pmc.cb = ctypes.sizeof(pmc)
                psapi.GetProcessMemoryInfo(p.h, ctypes.byref(pmc), pmc.cb)
                hc = ctypes.c_uint32()
                k32.GetProcessHandleCount(p.h, ctypes.byref(hc))
                proc = 0.0
                if p.ime in pre:
                    c0, s0 = pre[p.ime]
                    proc = (cpu - c0) / 1e7 / (sada - s0) * 100 / NCPU
                pre[p.ime] = (cpu, sada)
                self.redovi.append((round(sada - t0, 3), p.ime, round(proc, 2), pmc.PrivateUsage,
                                    niti.get(p.pid, 0), hc.value))
            time.sleep(0.25)
        with open(self.putanja, "w", newline="") as f:
            w = csv.writer(f)
            w.writerow(["s", "proces", "cpu_procenat_svih_jezgara", "privatno_b", "niti", "handle"])
            w.writerows(self.redovi)

    def maks(self, ime, kol):
        v = [r[kol] for r in self.redovi if r[1] == ime]
        return max(v) if v else None


class Proc:
    def __init__(self, ime, exe, args):
        self.ime = ime
        self.log = os.path.join(OUT, f"{OZNAKA}_{ime}.txt")
        r = subprocess.run([KONZOLA, "start", self.log, os.path.join(BIN, exe)] + [str(a) for a in args],
                           capture_output=True, text=True)
        self.pid = int(r.stdout.strip())
        self.h = k32.OpenProcess(0x00101000, False, self.pid)

    def ceka(self, ms):
        if k32.WaitForSingleObject(self.h, int(ms)) != 0:
            return None
        kod = ctypes.c_uint32()
        k32.GetExitCodeProcess(self.h, ctypes.byref(kod))
        return kod.value

    def q(self):
        subprocess.run([KONZOLA, "q", str(self.pid)])
        return self.ceka(15000)

    def tekst(self):
        with open(self.log, encoding="utf-8", errors="replace") as f:
            return f.read()


def poslednji_prikaz(tekst):
    """Poslednji potpun prikaz stabla iz loga Izvora: {id: (B, H, U, R, W)}, dodeljeno."""
    blokovi = tekst.split("Izvor: ukupno=")
    for blok in reversed(blokovi[1:]):
        cvorovi = {}
        for m in re.finditer(r"Agregator (\d+): B=([\d.]+) H=([\d.]+) U=([\d.]+) R=([\d.]+) W=([\d.]+)", blok):
            cvorovi[int(m.group(1))] = tuple(float(x) for x in m.groups()[1:])
        dodeljeno = float(re.search(r"dodeljeno=([\d.]+)", blok).group(1))
        if len(cvorovi) == 4:
            return cvorovi, dodeljeno, blok.strip().splitlines()
    return None, None, []


def main():
    prag = ["--prag-viska", PRAG]
    iz = Proc("izvor", "Izvor.exe", ["--port", P, "--ukupno", 1000])
    time.sleep(0.8)
    ko = Proc("koren", "Agregator.exe", ["--id", 1, "--port", P + 1, "--budzet", 600, "--roditelj", f"127.0.0.1:{P}"] + prag)
    time.sleep(1.5)
    r1 = Proc("region1", "Agregator.exe", ["--id", 2, "--port", P + 2, "--budzet", 250, "--roditelj", f"127.0.0.1:{P+1}"] + prag)
    r2 = Proc("region2", "Agregator.exe", ["--id", 3, "--port", P + 3, "--budzet", 300, "--roditelj", f"127.0.0.1:{P+1}"] + prag)
    time.sleep(1.5)
    pr = Proc("podregion", "Agregator.exe", ["--id", 4, "--port", P + 4, "--budzet", 25, "--roditelj", f"127.0.0.1:{P+3}"] + prag)
    time.sleep(2.5)

    brojaci = ["\\Processor(_Total)\\% Processor Time", "\\System\\Context Switches/sec",
               "\\System\\Threads", "\\TCPv4\\Segments/sec", "\\Memory\\Available MBytes"]
    for inst in ("Agregator", "Agregator#1", "Agregator#2", "Agregator#3", "Izvor"):
        for c in ("% Processor Time", "Private Bytes", "Thread Count", "Handle Count"):
            brojaci.append(f"\\Process({inst})\\{c}")
    perf_csv = os.path.join(OUT, f"{OZNAKA}_brojaci.csv")
    tp = subprocess.Popen(["typeperf"] + brojaci + ["-si", "1", "-o", perf_csv, "-f", "CSV", "-y"],
                          stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    time.sleep(5)   # typeperf daje prvi uzorak tek posle 2-3 s

    csv_pot = os.path.join(OUT, f"{OZNAKA}_potrosac.csv")
    pot = Proc("potrosac", "Potrosac.exe", ["--agregator", f"127.0.0.1:{P+2}", "--agregator2", f"127.0.0.1:{P+4}",
                                            "--prvi-id", 1000, "--uredjaja", 100, "--zahteva", 100,
                                            "--snaga", "1-30", "--zadrzavanje-ms", 50, "--csv", csv_pot])
    uz = Uzorkovac([iz, ko, r1, r2, pr, pot], os.path.join(OUT, f"{OZNAKA}_procesi.csv"))
    uz.start()
    t0 = time.perf_counter()
    kod_pot = pot.ceka(180000)
    trajanje = time.perf_counter() - t0
    time.sleep(4.5)   # STATUS i prikaz Izvora se osvezavaju jednom u sekundi
    prikaz, dodeljeno, linije = poslednji_prikaz(iz.tekst())
    uz.kraj.set()
    uz.join()
    tp.terminate()
    tp.wait(10)

    kraj = {}
    for p in (pr, r1, r2, ko):
        kraj[p.ime] = (p.q(), p.tekst())
    kod_iz = iz.q()

    # ---- provere ----
    rez = []
    txt = pot.tekst()
    rez.append(("Potrosac: provera i izlazni kod", "Provera" in txt and ": DA" in [l for l in txt.splitlines() if l.startswith("Provera")][-1][-4:] and kod_pot == 0,
                [l for l in txt.splitlines() if l.startswith("Provera")][-1] + f" | izlaz {kod_pot}"))
    redovi = list(csv.DictReader(open(csv_pot, encoding="utf-8")))
    parovi = {(r["uredjaj"], r["req_id"]) for r in redovi}
    odobreno = sum(r["ishod"] == "ODOBREN" for r in redovi)
    odbijeno = sum(r["ishod"] == "ODBIJEN" for r in redovi)
    ostalo = len(redovi) - odobreno - odbijeno
    rez.append(("10.000 jedinstvenih parova, svaki tacno jedan konacan odgovor",
                len(redovi) == 10000 and len(parovi) == 10000 and ostalo == 0,
                f"redova {len(redovi)}, parova {len(parovi)}, odobreno {odobreno}, odbijeno {odbijeno}, ostalo {ostalo}"))
    rez.append(("odobreno > 0 i odbijeno > 0", odobreno > 0 and odbijeno > 0, f"{odobreno} i {odbijeno}"))
    preko, preko_ok = 0, 0
    razlozi = {}
    for r in redovi:
        ulaz = 2 if int(r["uredjaj"]) < 1050 else 4
        if r["ishod"] == "ODBIJEN":
            razlozi[r["razlog"]] = razlozi.get(r["razlog"], 0) + 1
        if int(r["snaga_w"]) > BUDZET[ulaz] * 1000:
            preko += 1
            preko_ok += r["ishod"] == "ODBIJEN" and r["razlog"] == "BUDZET"
    rez.append(("zahtev preko B ulaznog agregatora uvek BUDZET", preko > 0 and preko == preko_ok,
                f"{preko_ok} od {preko} (Region 1 B = 250, Podregion B = 25 kW); razlozi odbijanja {razlozi}"))
    for ime, (kod, t) in kraj.items():
        m = re.search(r"Prekrsaja: (\d+), invarijante: (\S+)", t)
        rez.append((f"{ime}: bez prekrsaja tokom celog testa", m is not None and m.group(1) == "0" and m.group(2) == "vaze" and kod == 0,
                    (m.group(0) if m else "nema ispisa") + f" | izlaz {kod}"))
    if prikaz is None:
        rez.append(("prikaz Izvora sa 4 agregatora", False, "nije nadjen"))
    else:
        for i in (1, 2, 3, 4):
            B, H, U, R, W = prikaz[i]
            zbir = sum(prikaz[d][1] for d in DECA[i])
            ok = R == 0 and W == 0 and abs(U - zbir) < 0.0005 and H - U <= int(PRAG) / 100 * B + 0.0005
            rez.append((f"{IME[i]}: R = W = 0, U = zbir H dece, H - U <= prag",
                        ok, f"H={H:.3f} U={U:.3f} R={R:.3f} W={W:.3f}, zbir H dece {zbir:.3f}"))
        rez.append(("Izvor: dodela korenu = H korena", abs(dodeljeno - prikaz[1][1]) < 0.0005,
                    f"dodeljeno {dodeljeno:.3f}, H korena {prikaz[1][1]:.3f}"))
        if PRAG == "0":
            rez.append(("prag 0: sav visak vracen do Izvora", dodeljeno == 0 and all(prikaz[i][1] == 0 for i in prikaz),
                        f"dodeljeno {dodeljeno:.3f}"))
    rez.append(("Izvor: uredan izlaz", kod_iz == 0, f"izlaz {kod_iz}"))

    with open(os.path.join(OUT, f"{OZNAKA}_rezultat.txt"), "w", encoding="utf-8") as f:
        def p(s=""):
            print(s)
            f.write(s + "\n")
        p(f"== T1, prag {PRAG}%, pokretanje {PON}: Potrosac {trajanje:.2f} s")
        for naziv, ok, detalj in rez:
            p(f"  [{'DA' if ok else 'NE'}] {naziv}: {detalj}")
        for l in txt.splitlines():
            if l.startswith(("Odobreni:", "Odbijeni:", "Svi odgovori:", "Trajanje:")):
                p("  " + l)
        p("  Prikaz Izvora posle smirivanja:")
        for l in linije:
            p("    " + l.strip())
        for ime in ("potrosac", "region1", "podregion", "region2", "koren", "izvor"):
            p(f"  {ime}: CPU max {uz.maks(ime, 2)} % svih jezgara, privatno max {uz.maks(ime, 3)} B, "
              f"niti max {uz.maks(ime, 4)}, handle max {uz.maks(ime, 5)}")
        # najvece vrednosti brojaca
        try:
            red = list(csv.reader(open(perf_csv, encoding="utf-8", errors="replace")))
            zag, vrednosti = red[0], red[1:]
            for j, ime in enumerate(zag[1:], start=1):
                broj = [float(v[j]) for v in vrednosti if j < len(v) and v[j].strip() not in ("", " ")]
                if broj:
                    p(f"  max {ime.split(chr(92), 3)[-1]}: {max(broj):.1f} (uzoraka {len(broj)})")
        except Exception as e:  # noqa
            p(f"  brojaci: {e}")
        p(f"  SVE: {'DA' if all(ok for _, ok, _ in rez) else 'NE'}")


main()
