# T4-K1..K3 sa pravim programima (pomocna skripta, nije deo projekta).
# Upotreba: python -I t4k.py BIN KONZOLA OUT scenario [ponavljanje]
import ctypes, os, re, socket, struct, subprocess, sys, time

BIN, KONZOLA, OUT, SCEN = sys.argv[1:5]
PON = sys.argv[5] if len(sys.argv) > 5 else "1"
k32 = ctypes.WinDLL("kernel32", use_last_error=True)
SYNCHRONIZE, QUERY = 0x00100000, 0x1000
k32.OpenProcess.restype = ctypes.c_void_p
k32.WaitForSingleObject.argtypes = [ctypes.c_void_p, ctypes.c_uint32]
k32.GetExitCodeProcess.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_uint32)]
k32.TerminateProcess.argtypes = [ctypes.c_void_p, ctypes.c_uint32]
k32.CloseHandle.argtypes = [ctypes.c_void_p]


class Proc:
    def __init__(self, ime, exe, args):
        self.ime = ime
        self.log = os.path.join(OUT, f"{SCEN}_{PON}_{ime}.txt")
        r = subprocess.run([KONZOLA, "start", self.log, os.path.join(BIN, exe)] + [str(a) for a in args],
                           capture_output=True, text=True)
        self.pid = int(r.stdout.strip())
        self.h = k32.OpenProcess(0x00101001, False, self.pid)
        if not self.h:
            raise RuntimeError(f"{ime}: OpenProcess nije uspeo ({ctypes.get_last_error()})")
        self.t0 = time.perf_counter()

    def ceka(self, ms):
        """Ceka izlaz najvise ms. Vraca izlazni kod ili None."""
        if k32.WaitForSingleObject(self.h, int(ms)) != 0:
            return None
        kod = ctypes.c_uint32()
        k32.GetExitCodeProcess(self.h, ctypes.byref(kod))
        return kod.value

    def signal(self, vrsta):
        """q ili ctrlc; vraca (ms do izlaza, izlazni kod)."""
        t = time.perf_counter()
        subprocess.run([KONZOLA, "q" if vrsta == "q" else "ctrlc", str(self.pid)])
        kod = self.ceka(15000)
        return round((time.perf_counter() - t) * 1000), kod

    def ubij(self):
        """Nasilno gašenje (TerminateProcess) uz proveru da je proces zaista izašao."""
        if self.ceka(0) is not None:
            raise RuntimeError(f"{self.ime} (PID {self.pid}) je već izašao, a trebalo je da ga ugasimo")
        if not k32.TerminateProcess(self.h, 1):
            raise RuntimeError(f"TerminateProcess za {self.ime} (PID {self.pid}) nije uspeo: "
                               f"{ctypes.get_last_error()}")
        if self.ceka(5000) is None:
            raise RuntimeError(f"{self.ime} (PID {self.pid}) nije izašao 5 s posle TerminateProcess")

    def tekst(self):
        with open(self.log, encoding="utf-8", errors="replace") as f:
            return f.read()

    def red(self, uzorak):
        nadjeni = [l for l in self.tekst().splitlines() if re.search(uzorak, l)]
        return nadjeni[-1] if nadjeni else "(nema)"


def izvor(port, ukupno=100000):
    p = Proc("izvor", "Izvor.exe", ["--port", port, "--ukupno", ukupno])
    time.sleep(0.7)
    return p


def agr(ime, id_, port, budzet, roditelj, *dodatno):
    p = Proc(ime, "Agregator.exe", ["--id", id_, "--port", port, "--budzet", budzet,
                                     "--roditelj", f"127.0.0.1:{roditelj}"] + list(dodatno))
    return p


def potrosac_fg(ime, args, timeout=180):
    log = os.path.join(OUT, f"{SCEN}_{PON}_{ime}.txt")
    t = time.perf_counter()
    with open(log, "w") as f:
        r = subprocess.run([os.path.join(BIN, "Potrosac.exe")] + [str(a) for a in args], stdout=f,
                           stderr=subprocess.STDOUT, timeout=timeout)
    ms = round((time.perf_counter() - t) * 1000)
    with open(log, encoding="utf-8", errors="replace") as f:
        txt = f.read()
    return r.returncode, ms, txt


def nadji(txt, uzorak):
    m = [l for l in txt.splitlines() if re.search(uzorak, l)]
    return m[-1] if m else "(nema)"


def ugasi(*procesi):
    for p in procesi:
        if p.ceka(0) is None:
            ms, kod = p.signal("q")
            print(f"  q {p.ime}: {ms} ms, izlaz {kod}; {p.red('Ugaseno')}")
        else:
            print(f"  {p.ime} je vec izasao")


def stanje(p):
    for u in ("Stanje", "Zahteva:", "Mreza:", "Prekrsaja"):
        print("   ", p.red(u))


def potrosac_sazetak(txt):
    for u in ("Registrovano", "Poslato", "Izgubljeno", "Prekinuto", "REVOKE", "Prekida veze",
              r"^Odobreni:", "Provera", "Spor klijent", "Izlazni"):
        l = nadji(txt, u)
        if l != "(nema)":
            print("   ", l)


# ---------------------------------------------------------------------------------------------
def k1():
    """100 veza i spor klijent na istom agregatoru."""
    iz = izvor(7000)
    ko = agr("koren", 1, 7001, 50000, 7000)
    time.sleep(1.2)
    rg = agr("region", 2, 7002, 20000, 7001)
    time.sleep(1.5)
    kod, ms, txt = potrosac_fg("osnovno", ["--agregator", "127.0.0.1:7002", "--prvi-id", 1000,
                                            "--uredjaja", 100, "--zahteva", 100, "--snaga", "1-20",
                                            "--zadrzavanje-ms", 10])
    print(f"  bez sporog klijenta: izlaz {kod}, {ms} ms")
    potrosac_sazetak(txt)
    time.sleep(2.5)
    spor = Proc("spor", "Potrosac.exe", ["--agregator", "127.0.0.1:7002", "--prvi-id", 5000,
                                         "--zahteva", 10000, "--snaga", "0.001-0.001", "--spor"])
    time.sleep(1.5)
    t_pocetak = time.perf_counter()
    kod, ms, txt = potrosac_fg("uz_sporog", ["--agregator", "127.0.0.1:7002", "--prvi-id", 2000,
                                              "--uredjaja", 100, "--zahteva", 100, "--snaga", "1-20",
                                              "--zadrzavanje-ms", 10])
    print(f"  dok spor klijent ne cita: izlaz {kod}, {ms} ms")
    potrosac_sazetak(txt)
    kod_s = spor.ceka(40000)
    print(f"  spor klijent: izlaz {kod_s}, ukupno {round((time.perf_counter() - spor.t0) * 1000)} ms")
    potrosac_sazetak(spor.tekst())
    ugasi(rg, ko, iz)
    stanje(rg)


def raw_poruka(tip, telo):
    return struct.pack(">HH", tip, len(telo)) + telo


def raw_citaj(s, ms):
    s.settimeout(ms / 1000)
    podaci = b""
    try:
        while True:
            d = s.recv(4096)
            if not d:
                return podaci, True
            podaci += d
    except socket.timeout:
        return podaci, False
    except OSError:
        return podaci, True


def raw_poruke(podaci):
    out = []
    while len(podaci) >= 4:
        tip, duz = struct.unpack(">HH", podaci[:4])
        out.append((tip, podaci[4:4 + duz]))
        podaci = podaci[4 + duz:]
    return out


def k2():
    """Dupli ID (agregator i uredjaj), poruka pre potvrde, ponovna veza posle pada roditelja."""
    iz = izvor(7100)
    ko = agr("koren", 1, 7101, 2000, 7100)
    time.sleep(1.2)
    rg = agr("region", 2, 7102, 1000, 7101)
    time.sleep(1.5)

    # a) agregator sa istim ID-jem 2 ispod korena, dok pravi Region 2 radi
    dupli = agr("dupli_agr", 2, 7103, 100, 7101)
    kod, ms, txt = potrosac_fg("a_uredjaji", ["--agregator", "127.0.0.1:7102", "--prvi-id", 1000,
                                               "--uredjaja", 20, "--zahteva", 50, "--snaga", "1-5",
                                               "--zadrzavanje-ms", 10])
    time.sleep(max(0.0, 7 - (time.perf_counter() - dupli.t0)))
    print(f"  a) dupli agregator ID 2 radio {round(time.perf_counter() - dupli.t0, 1)} s")
    ugasi(dupli)
    stanje(dupli)
    print(f"  a) uredjaji na pravom Regionu: izlaz {kod}")
    potrosac_sazetak(txt)

    # b) dva Potrosaca sa istim ID-jem uredjaja 1500
    x = Proc("b_prvi", "Potrosac.exe", ["--agregator", "127.0.0.1:7102", "--prvi-id", 1500,
                                       "--zahteva", 150, "--snaga", "1-1", "--zadrzavanje-ms", 20,
                                       "--csv", os.path.join(OUT, f"k2_{PON}_x.csv")])
    time.sleep(0.6)
    kod_y, ms_y, txt_y = potrosac_fg("b_drugi", ["--agregator", "127.0.0.1:7102", "--prvi-id", 1500,
                                                  "--zahteva", 5, "--snaga", "1-1",
                                                  "--csv", os.path.join(OUT, f"k2_{PON}_y.csv")])
    kod_x = x.ceka(30000)
    print(f"  b) prvi Potrosac (ID 1500): izlaz {kod_x}")
    potrosac_sazetak(x.tekst())
    print(f"  b) drugi Potrosac (isti ID): izlaz {kod_y}, {ms_y} ms")
    potrosac_sazetak(txt_y)
    print("   ", nadji(txt_y, "odbijenih registracija"))
    xs = [l.split(",") for l in open(os.path.join(OUT, f"k2_{PON}_x.csv")).read().splitlines()[1:]]
    ys = [l.split(",") for l in open(os.path.join(OUT, f"k2_{PON}_y.csv")).read().splitlines()[1:]]
    x_kraj = max(int(r[8]) if r[8] != "0" else int(r[7]) for r in xs)
    y_prvi = min(int(r[6]) for r in ys)
    print(f"    prvi zahtev drugog poslat {y_prvi - x_kraj} ms posle poslednjeg kraja prvog")

    # c) POWER_REQ pre REGISTER, pa uredna registracija
    s = socket.create_connection(("127.0.0.1", 7102))
    s.sendall(raw_poruka(3, struct.pack(">III", 1, 10000, 5000)))
    podaci, zatvoren = raw_citaj(s, 1500)
    print(f"  c) POWER_REQ pre REGISTER: odgovora {len(raw_poruke(podaci))}, veza zatvorena: {zatvoren}")
    if zatvoren:
        s.close()
        s = socket.create_connection(("127.0.0.1", 7102))
    s.sendall(raw_poruka(1, struct.pack(">BII", 1, 1700, 0)))
    podaci, _ = raw_citaj(s, 1000)
    print(f"     REGISTER posle toga: {[(t, b.hex()) for t, b in raw_poruke(podaci)]}")
    s.sendall(raw_poruka(3, struct.pack(">III", 1, 10000, 5000)))
    podaci, _ = raw_citaj(s, 1000)
    odg = raw_poruke(podaci)
    print(f"     POWER_REQ posle potvrde: {[(t, b.hex()) for t, b in odg]}")
    if odg and odg[0][0] == 4 and odg[0][1][4] == 1:
        s.sendall(raw_poruka(5, struct.pack(">II", 1, 10000)))
        time.sleep(0.3)
    s.close()

    # d) pad roditelja (korena) usred rada, pa ponovno pokretanje
    pot = Proc("d_uredjaji", "Potrosac.exe", ["--agregator", "127.0.0.1:7102", "--prvi-id", 3000,
                                              "--uredjaja", 50, "--zahteva", 400, "--snaga", "1-5",
                                              "--zadrzavanje-ms", 10])
    time.sleep(1.0)
    ko.ubij()
    t_pad = time.perf_counter()
    time.sleep(0.5)
    ko = agr("koren2", 1, 7101, 2000, 7100)
    povezan = None
    pocetno = rg.tekst().count("povezan sa")
    while time.perf_counter() - t_pad < 10:
        if rg.tekst().count("povezan sa") > pocetno:
            povezan = round((time.perf_counter() - t_pad) * 1000)
            break
        time.sleep(0.02)
    print(f"  d) koren ubijen; Region se ponovo povezao posle {povezan} ms")
    kod_p = pot.ceka(60000)
    print(f"  d) uredjaji: izlaz {kod_p}")
    potrosac_sazetak(pot.tekst())
    time.sleep(2.5)
    ugasi(rg, ko, iz)
    stanje(rg)


def k3():
    """Prekid tokom slanja, nedostupan roditelj, q i Ctrl+C za sva tri programa pod opterecenjem."""
    # a) nedostupan roditelj
    sam = agr("bez_roditelja", 9, 7290, 100, 7299)
    time.sleep(5)
    ms, kod = sam.signal("q")
    print(f"  a) Agregator bez roditelja 5 s, q: {ms} ms, izlaz {kod}")
    print("   ", sam.red("Ugaseno"), "|", sam.red("Mreza:").split("Roditelj:")[-1])
    nedost = Proc("pot_bez_agr", "Potrosac.exe", ["--agregator", "127.0.0.1:7298", "--prvi-id", 1000,
                                                  "--uredjaja", 10])
    time.sleep(3)
    ms, kod = nedost.signal("ctrlc")
    print(f"  a) Potrosac bez agregatora 3 s, Ctrl+C: {ms} ms, izlaz {kod}")

    # b) prekid tokom slanja: Potrosac ubijen usred rada
    iz = izvor(7200)
    ko = agr("koren", 1, 7201, 50000, 7200)
    time.sleep(1.2)
    rg = agr("region", 2, 7202, 20000, 7201)
    time.sleep(1.5)
    pot = Proc("b_ubijen", "Potrosac.exe", ["--agregator", "127.0.0.1:7202", "--prvi-id", 1000,
                                            "--uredjaja", 100, "--zahteva", 2000, "--snaga", "1-20",
                                            "--zadrzavanje-ms", 10])
    time.sleep(1.5)
    pre = len(iz.tekst().splitlines())
    pot.ubij()
    t_ubijen = time.perf_counter()
    u_karantinu = oslobodjeno = None
    while time.perf_counter() - t_ubijen < 8:
        linije = [l for l in iz.tekst().splitlines()[pre:] if "Agregator 2:" in l and "uredjaja 0," in l]
        if linije and u_karantinu is None and "U=0.000" not in linije[0]:
            u_karantinu = linije[0].split("U=")[1].split()[0]
        if any("U=0.000" in l for l in linije):
            oslobodjeno = round((time.perf_counter() - t_ubijen) * 1000)
            break
        time.sleep(0.05)
    print(f"  b) Potrosac (100 uredjaja) ubijen usred rada: U Regiona u karantinu {u_karantinu} kW, "
          f"U = 0 na prikazu Izvora posle {oslobodjeno} ms")
    time.sleep(1.0)

    # c) q i Ctrl+C pod opterecenjem
    for vrsta in ("ctrlc", "q"):
        pot = Proc(f"c_{vrsta}", "Potrosac.exe", ["--agregator", "127.0.0.1:7202", "--prvi-id", 1000,
                                                  "--uredjaja", 100, "--zahteva", 2000,
                                                  "--snaga", "1-20", "--zadrzavanje-ms", 10])
        time.sleep(1.5)
        ms, kod = pot.signal(vrsta)
        print(f"  c) Potrosac pod opterecenjem, {vrsta}: {ms} ms, izlaz {kod}; "
              f"{pot.red('Krug 1')} {pot.red('neposlato')}")
        time.sleep(2.5)
    # Izvor pod opterecenjem (Potrosac radi, koren salje upite)
    pot = Proc("c_izvor", "Potrosac.exe", ["--agregator", "127.0.0.1:7202", "--prvi-id", 1000,
                                           "--uredjaja", 100, "--zahteva", 2000, "--snaga", "1-20",
                                           "--zadrzavanje-ms", 10])
    time.sleep(1.5)
    v_iz = "ctrlc" if PON in ("1", "3") else "q"
    ms, kod = iz.signal(v_iz)
    print(f"  c) Izvor pod opterecenjem, {v_iz}: {ms} ms, izlaz {kod}; {iz.red('Ugaseno')}")
    kod_p = pot.ceka(90000)
    print(f"     uredjaji posle gasenja Izvora: izlaz {kod_p}")
    potrosac_sazetak(pot.tekst())
    time.sleep(1.0)
    # Agregator (Region) pod opterecenjem
    pot = Proc("c_agr", "Potrosac.exe", ["--agregator", "127.0.0.1:7202", "--prvi-id", 1000,
                                         "--uredjaja", 100, "--zahteva", 2000, "--snaga", "1-20",
                                         "--zadrzavanje-ms", 10])
    time.sleep(1.5)
    v_rg = "q" if PON in ("1", "3") else "ctrlc"
    ms, kod = rg.signal(v_rg)
    print(f"  c) Agregator (Region) pod opterecenjem, {v_rg}: {ms} ms, izlaz {kod}; {rg.red('Ugaseno')}")
    stanje(rg)
    kod_p = pot.ceka(90000)
    print(f"     uredjaji posle gasenja Regiona: izlaz {kod_p}, "
          f"{round((time.perf_counter() - pot.t0) * 1000)} ms od pocetka")
    potrosac_sazetak(pot.tekst())
    v_ko = "ctrlc" if PON in ("1", "3") else "q"
    ms, kod = ko.signal(v_ko)
    print(f"  c) koren bez roditelja i dece, {v_ko}: {ms} ms, izlaz {kod}; {ko.red('Ugaseno')}")
    stanje(ko)


{"k1": k1, "k2": k2, "k3": k3}[SCEN]()
