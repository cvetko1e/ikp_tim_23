# T3: UMDH snimci istog zivog procesa pre i posle ponovljenog opterecenja (pomocna skripta).
# Upotreba: python -I t3.py BIN KONZOLA UMDH OUT sesija(a|b|p) [ciklusa]
import ctypes, os, subprocess, sys, time

BIN, KONZOLA, UMDH, OUT, SES = sys.argv[1:6]
CIKLUSA = int(sys.argv[6]) if len(sys.argv) > 6 else 3
os.makedirs(OUT, exist_ok=True)
k32 = ctypes.WinDLL("kernel32", use_last_error=True)
k32.OpenProcess.restype = ctypes.c_void_p
k32.WaitForSingleObject.argtypes = [ctypes.c_void_p, ctypes.c_uint32]
k32.GetExitCodeProcess.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_uint32)]
k32.TerminateProcess.argtypes = [ctypes.c_void_p, ctypes.c_uint32]
k32.GetProcessHandleCount.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_uint32)]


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
psapi.GetProcessMemoryInfo.argtypes = [ctypes.c_void_p, ctypes.POINTER(PMC), ctypes.c_uint32]
k32.CreateToolhelp32Snapshot.restype = ctypes.c_void_p
k32.Process32First.argtypes = [ctypes.c_void_p, ctypes.POINTER(PROCESSENTRY32)]
k32.Process32Next.argtypes = [ctypes.c_void_p, ctypes.POINTER(PROCESSENTRY32)]


def niti(pid):
    snap = k32.CreateToolhelp32Snapshot(2, 0)
    e = PROCESSENTRY32()
    e.dwSize = ctypes.sizeof(e)
    ok = k32.Process32First(snap, ctypes.byref(e))
    n = 0
    while ok:
        if e.th32ProcessID == pid:
            n = e.cntThreads
        ok = k32.Process32Next(snap, ctypes.byref(e))
    k32.CloseHandle(ctypes.c_void_p(snap))
    return n


class Proc:
    def __init__(self, ime, exe, args):
        self.ime = ime
        self.log = os.path.join(OUT, f"{SES}_{ime}.txt")
        r = subprocess.run([KONZOLA, "start", self.log, os.path.join(BIN, exe)] + [str(a) for a in args],
                           capture_output=True, text=True)
        self.pid = int(r.stdout.strip())
        self.h = k32.OpenProcess(0x00101411, False, self.pid)
        if not self.h:
            raise RuntimeError(f"{ime}: OpenProcess nije uspeo ({ctypes.get_last_error()})")

    def ceka(self, ms):
        if k32.WaitForSingleObject(self.h, int(ms)) != 0:
            return None
        kod = ctypes.c_uint32()
        k32.GetExitCodeProcess(self.h, ctypes.byref(kod))
        return kod.value

    def taster(self, t):
        subprocess.run([KONZOLA, t, str(self.pid)])

    def ubij(self):
        """Nasilno gašenje (TerminateProcess) uz proveru da je proces zaista izašao."""
        if self.ceka(0) is not None:
            raise RuntimeError(f"{self.ime} (PID {self.pid}) je već izašao, a trebalo je da ga ugasimo")
        if not k32.TerminateProcess(self.h, 1):
            raise RuntimeError(f"TerminateProcess za {self.ime} (PID {self.pid}) nije uspeo: "
                               f"{ctypes.get_last_error()}")
        if self.ceka(5000) is None:
            raise RuntimeError(f"{self.ime} (PID {self.pid}) nije izašao 5 s posle TerminateProcess")

    def stanje(self):
        hc = ctypes.c_uint32()
        k32.GetProcessHandleCount(self.h, ctypes.byref(hc))
        pmc = PMC()
        pmc.cb = ctypes.sizeof(pmc)
        psapi.GetProcessMemoryInfo(self.h, ctypes.byref(pmc), pmc.cb)
        return {"handle": hc.value, "niti": niti(self.pid), "privatno": pmc.PrivateUsage}

    def umdh(self, oznaka):
        if os.environ.get("T3_BEZ_UMDH"):
            return None
        f = os.path.join(OUT, f"{SES}_{self.ime}_{oznaka}.umdh")
        env = dict(os.environ, _NT_SYMBOL_PATH=BIN)
        subprocess.run([UMDH, f"-p:{self.pid}", f"-f:{f}"], env=env, capture_output=True)
        return f


def diff(p, a, b):
    if a is None:
        return "(bez UMDH)"
    out = os.path.join(OUT, f"{SES}_{p.ime}_razlika.txt")
    env = dict(os.environ, _NT_SYMBOL_PATH=BIN)
    with open(out, "w") as f:
        subprocess.run([UMDH, a, b], stdout=f, stderr=subprocess.STDOUT, env=env)
    return out


def potrosac(ime, args, ubij_posle=None):
    p = Proc(ime, "Potrosac.exe", args)
    if ubij_posle is not None:
        time.sleep(ubij_posle)
        p.ubij()
        return "ubijen"
    return p.ceka(120000)


POT = ["--prvi-id", 1000, "--uredjaja", 100, "--zahteva", 100, "--snaga", "1-20", "--zadrzavanje-ms", 10]


def drvo(p0):
    iz = Proc("izvor", "Izvor.exe", ["--port", p0, "--ukupno", 1000])
    time.sleep(0.8)
    ko = Proc("koren", "Agregator.exe", ["--id", 1, "--port", p0 + 1, "--budzet", 600, "--roditelj", f"127.0.0.1:{p0}"])
    time.sleep(1.5)
    r1 = Proc("region1", "Agregator.exe", ["--id", 2, "--port", p0 + 2, "--budzet", 250, "--roditelj", f"127.0.0.1:{p0+1}"])
    r2 = Proc("region2", "Agregator.exe", ["--id", 3, "--port", p0 + 3, "--budzet", 300, "--roditelj", f"127.0.0.1:{p0+1}"])
    time.sleep(1.5)
    pr = Proc("podregion", "Agregator.exe", ["--id", 4, "--port", p0 + 4, "--budzet", 200, "--roditelj", f"127.0.0.1:{p0+3}"])
    time.sleep(2.5)
    return iz, ko, r1, r2, pr


def normalan_krug(p0, i):
    return potrosac(f"normalan{i}", ["--agregator", f"127.0.0.1:{p0+2}", "--agregator2", f"127.0.0.1:{p0+4}"] + POT)


def zapisi(ciljevi, oznaka, stanja):
    for p in ciljevi:
        stanja.setdefault(p.ime, {})[oznaka] = p.stanje()


def izvestaj(ciljevi, stanja, snimci):
    for p in ciljevi:
        a, b = snimci[p.ime]
        d = diff(p, a, b)
        s0, s1 = stanja[p.ime]["pre"], stanja[p.ime]["posle"]
        print(f"  {p.ime}: handle {s0['handle']} -> {s1['handle']}, niti {s0['niti']} -> {s1['niti']}, "
              f"privatno {s0['privatno']} -> {s1['privatno']} B; razlika UMDH: {d}")


def ses_a():
    """Ciljevi Izvor i Region 1. Prekidi: Potrosac ubijen usred rada, pad i povratak korena."""
    p0 = 6900
    iz, ko, r1, r2, pr = drvo(p0)
    ciljevi = [iz, r1]
    print("  zagrevanje:", normalan_krug(p0, 0))
    time.sleep(3.5)
    stanja, snimci = {}, {}
    zapisi(ciljevi, "pre", stanja)
    pre = {p.ime: p.umdh("pre") for p in ciljevi}
    for c in range(1, CIKLUSA + 1):
        print(f"  ciklus {c}:", potrosac(f"ubijen{c}", ["--agregator", f"127.0.0.1:{p0+2}", "--agregator2",
                                                         f"127.0.0.1:{p0+4}", "--prvi-id", 1000, "--uredjaja", 100,
                                                         "--zahteva", 1000, "--snaga", "1-20",
                                                         "--zadrzavanje-ms", 10], ubij_posle=1.0), end=" ")
        ko.ubij()
        time.sleep(0.5)
        ko = Proc(f"koren_{c}", "Agregator.exe", ["--id", 1, "--port", p0 + 1, "--budzet", 600,
                                                  "--roditelj", f"127.0.0.1:{p0}"])
        time.sleep(4.0)   # Region 1 i Region 2 se vracaju 2 s posle prekida
        print("normalan:", normalan_krug(p0, c))
        time.sleep(3.5)
    zapisi(ciljevi, "posle", stanja)
    for p in ciljevi:
        snimci[p.ime] = (pre[p.ime], p.umdh("posle"))
    izvestaj(ciljevi, stanja, snimci)
    for p in (pr, r2, r1, ko, iz):
        p.taster("q")
        print(f"  q {p.ime}: izlaz {p.ceka(15000)}")


def ses_b():
    """Cilj koren. Prekidi: Potrosac ubijen, pad Regiona 2 (dete), pad Izvora (roditelj)."""
    p0 = 6950
    iz, ko, r1, r2, pr = drvo(p0)
    ciljevi = [ko]
    print("  zagrevanje:", normalan_krug(p0, 0))
    time.sleep(3.5)
    stanja, snimci = {}, {}
    zapisi(ciljevi, "pre", stanja)
    pre = {p.ime: p.umdh("pre") for p in ciljevi}
    for c in range(1, CIKLUSA + 1):
        print(f"  ciklus {c}:", potrosac(f"ubijen{c}", ["--agregator", f"127.0.0.1:{p0+2}", "--agregator2",
                                                         f"127.0.0.1:{p0+4}", "--prvi-id", 1000, "--uredjaja", 100,
                                                         "--zahteva", 1000, "--snaga", "1-20",
                                                         "--zadrzavanje-ms", 10], ubij_posle=1.0), end=" ")
        r2.ubij()
        iz.ubij()
        time.sleep(0.5)
        iz = Proc(f"izvor_{c}", "Izvor.exe", ["--port", p0, "--ukupno", 1000])
        r2 = Proc(f"region2_{c}", "Agregator.exe", ["--id", 3, "--port", p0 + 3, "--budzet", 300,
                                                    "--roditelj", f"127.0.0.1:{p0+1}"])
        time.sleep(5.0)
        print("normalan:", normalan_krug(p0, c))
        time.sleep(3.5)
    zapisi(ciljevi, "posle", stanja)
    for p in ciljevi:
        snimci[p.ime] = (pre[p.ime], p.umdh("posle"))
    izvestaj(ciljevi, stanja, snimci)
    for p in (pr, r2, r1, ko, iz):
        p.taster("q")
        print(f"  q {p.ime}: izlaz {p.ceka(15000)}")


def ses_p():
    """Cilj Potrosac: --krugova N --pauza, snimci posle 1. i poslednjeg kruga."""
    p0 = 7050
    iz, ko, r1, r2, pr = drvo(p0)
    krugova = CIKLUSA + 1
    pot = Proc("potrosac", "Potrosac.exe", ["--agregator", f"127.0.0.1:{p0+2}", "--agregator2", f"127.0.0.1:{p0+4}",
                                            "--krugova", krugova, "--pauza"] + POT)

    def cekaj_pauzu(n):
        rok = time.time() + 60
        while time.time() < rok:
            if open(pot.log, encoding="utf-8", errors="replace").read().count("Enter za") >= n:
                return True
            time.sleep(0.1)
        return False

    stanja = {}
    assert cekaj_pauzu(1)
    time.sleep(0.5)
    stanja["pre"] = pot.stanje()
    a = pot.umdh("pre")
    for k in range(2, krugova + 1):
        if k == 3:
            # prekid usred kruga: Region 2 pada i vraca se (uredjaji na Podregionu dobijaju REVOKE)
            pot.taster("enter")
            time.sleep(0.4)
            r2.ubij()
            r2 = Proc(f"region2_{k}", "Agregator.exe", ["--id", 3, "--port", p0 + 3, "--budzet", 300,
                                                        "--roditelj", f"127.0.0.1:{p0+1}"])
        else:
            pot.taster("enter")
        assert cekaj_pauzu(k), f"krug {k}"
        time.sleep(0.5)
    stanja["posle"] = pot.stanje()
    b = pot.umdh("posle")
    d = diff(pot, a, b)
    print(f"  potrosac: handle {stanja['pre']['handle']} -> {stanja['posle']['handle']}, niti "
          f"{stanja['pre']['niti']} -> {stanja['posle']['niti']}, privatno {stanja['pre']['privatno']} -> "
          f"{stanja['posle']['privatno']} B; razlika UMDH: {d}")
    pot.taster("enter")
    print(f"  potrosac izlaz: {pot.ceka(15000)}")
    for p in (pr, r2, r1, ko, iz):
        p.taster("q")
        print(f"  q {p.ime}: izlaz {p.ceka(15000)}")


{"a": ses_a, "b": ses_b, "p": ses_p}[SES]()
