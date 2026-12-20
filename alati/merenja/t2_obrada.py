# Obrada stress testa 2 (T2) za jedan ili vise krugova iz t2.py (pomocna skripta).
# Upotreba: python -I t2_obrada.py IZLAZ KRUG [KRUG ...]
#
# Grupe (lokalno, koren, izvor, pokriven, druga_snaga, bez_putanje, ...) i percentile racuna nezavisno od
# Putanje.exe, iz CSV-a Potrosaca i tragova cvorova, pa ih poredi sa izvestajem Putanje.exe. Ispisuje
# broj razlika (ocekivano 0), raspored grupa, p50/p95/p99/max ciljne grupe po ulaznom cvoru za sve krugove
# zajedno, proveru kriterijuma broja uzoraka i proseke PerfMon brojaca. Obradjuje one slucajeve koje
# t2.py jeste izmerio (vidi SLUCAJEVI u t2.py), ali iste u svim navedenim krugovima.
import collections, csv, os, re, statistics, sys

IZLAZ, KRUGOVI = sys.argv[1], sys.argv[2:]
SVI_SLUCAJEVI = ["lokalno", "koren", "izvor"]
ULAZI = (2, 4)                # Region 1 i Podregion
MERENJA = ["izol2", "izol4", "u10", "u100"]
NAJMANJE_KRUG, NAJMANJE_UKUPNO = 500, 1500     # kriterijum tima, za merenje sa 10 uredjaja


def fajl(k, ime):
    return os.path.join(IZLAZ, f"krug{k}", ime)


def ucitaj(putanja):
    return list(csv.DictReader(open(putanja)))


SLUCAJEVI = [s for s in SVI_SLUCAJEVI if os.path.exists(fajl(KRUGOVI[0], f"{s}_trag1.csv"))]
if not SLUCAJEVI:
    raise SystemExit(f"nema merenja u {fajl(KRUGOVI[0], '')}")
for k in KRUGOVI:
    for s in SLUCAJEVI:
        if not os.path.exists(fajl(k, f"{s}_trag1.csv")):
            raise SystemExit(f"krug {k} nema slucaj {s}")


def percentil(a, p):           # a je sortiran; najmanja vrednost od koje je bar p% uzoraka manje ili jednako
    return a[max(0, -(-p * len(a) // 100) - 1)]


def grupa(zapisi, p):
    """Prati zahtev uredjaja kroz tragove cvorova. Vraca (grupa, dubina, ulazni cvor)."""
    if p["ishod"] != "ODOBREN":
        return (p["ishod"].lower(), 0, 0)
    kljuc = (p["uredjaj"], p["req_id"])
    od, do = int(p["poslat_ms"]), int(p["odgovor_ms"])
    nivo = 0
    ulaz = 0
    while True:
        m = [r for r in zapisi[kljuc] if od <= int(r["vreme_ms"]) <= do]
        if len(m) != 1 or m[0]["razlog"] != "OK":
            return ("bez_putanje", 0, ulaz)
        r = m[0]
        nivo += 1
        up = r["up_req_id"]
        ulaz = ulaz or int(r["cvor"])
        if up == "0":          # odluka je doneta na ovom cvoru
            if r["cekao"] == "1":
                g = ("pokriven", 0)
            elif nivo == 1:
                g = ("lokalno", 1)
            elif r["cvor"] == "1":
                g = ("koren", nivo)
            else:
                g = ("medjucvor", nivo)
            return g + (ulaz,)
        if r["odgovor_req_id"] != up:
            return ("druga_snaga", 0, ulaz)
        if r["cvor"] == "1":
            return ("izvor", nivo, ulaz)
        kljuc = (r["cvor"], up)
        do = int(r["vreme_ms"])


razlika_grupa = razlika_percentila = ukupno = 0
uzorci = collections.defaultdict(lambda: collections.defaultdict(list))
ishodi = collections.defaultdict(collections.Counter)
for k in KRUGOVI:
    for s in SLUCAJEVI:
        zapisi = collections.defaultdict(list)
        for i in (1, 2, 3, 4):
            for r in ucitaj(fajl(k, f"{s}_trag{i}.csv")):
                zapisi[(r["posiljalac"], r["req_id"])].append(r)
        for n in MERENJA:
            potrosac = ucitaj(fajl(k, f"{s}_{n}.csv"))
            putanje = ucitaj(fajl(k, f"{s}_{n}_putanje.csv"))
            if len(potrosac) != len(putanje):
                raise SystemExit(f"krug {k}, {s}/{n}: Potrosac ima {len(potrosac)} redova, a Putanje {len(putanje)}")
            po_grupi = collections.defaultdict(list)
            for p, a in zip(potrosac, putanje):
                g, d, u = grupa(zapisi, p)
                ukupno += 1
                razlika_grupa += g != (a["grupa"] if a["grupa"] != "istekao" else "odbijen")
                ishodi[s, n][g] += 1
                if p["ishod"] == "ODOBREN":
                    uzorci[s, n, u, g, d][k].append(int(p["kasnjenje_us"]))
                    po_grupi[u, g].append(int(p["kasnjenje_us"]))
            izvestaj = open(fajl(k, f"{s}_{n}_izvestaj.txt")).read()
            for (u, g), a in po_grupi.items():
                a.sort()
                q = re.search(rf"^{u} +{g} +\S+ +(\d+) +(\S+) +(\S+) +(\S+) +(\S+)", izvestaj, re.M)
                moje = [f"{x / 1000:.3f}" for x in (percentil(a, 50), percentil(a, 95), percentil(a, 99), a[-1])]
                razlika_percentila += not (q and int(q[1]) == len(a) and moje == list(q.groups()[1:]))

print(f"zahteva {ukupno}, razlika u grupama {razlika_grupa}, razlika u percentilima {razlika_percentila}")
for s in SLUCAJEVI:
    for n in MERENJA:
        print(s, n, dict(ishodi[s, n]))

print("\ncilj po slucaju, svi krugovi zajedno (ms); u zagradi p50 po krugu")
kriterijum = True
for s in SLUCAJEVI:
    for n in MERENJA:
        for (a, b, u, g, d), v in sorted(uzorci.items(), key=lambda x: (x[0][2], x[0][3])):
            if (a, b) != (s, n) or g != s:
                continue
            x = sorted(sum(v.values(), []))
            po_krugu = [len(v.get(k, [])) for k in KRUGOVI]
            p50_krug = ", ".join(f"{percentil(sorted(y), 50) / 1000:.3f}" for y in v.values())
            print(f"{s:8}{n:6} ulaz {u} dubina {d} n={len(x):6} p50 {percentil(x, 50) / 1000:.3f} "
                  f"p95 {percentil(x, 95) / 1000:.3f} p99 {percentil(x, 99) / 1000:.3f} max {x[-1] / 1000:.3f}  "
                  f"({p50_krug}) po krugu {po_krugu}")
# Kriterijum se proverava za obe grane svakog slucaja; grana bez ijednog uzorka ciljne grupe ne prolazi.
for s in SLUCAJEVI:
    for u in ULAZI:
        v = collections.defaultdict(list)
        for (a, b, ul, g, d), w in uzorci.items():
            if (a, b, ul, g) == (s, "u10", u, s):
                for k, y in w.items():
                    v[k] += y
        po_krugu = [len(v.get(k, [])) for k in KRUGOVI]
        if min(po_krugu) < NAJMANJE_KRUG or sum(po_krugu) < NAJMANJE_UKUPNO:
            kriterijum = False
            print(f"kriterijum nije ispunjen: {s}, ulaz {u}, po krugu {po_krugu}")
print(f"\nkriterijum za 10 uredjaja (bar {NAJMANJE_KRUG} po grani u svakom krugu i {NAJMANJE_UKUPNO} ukupno): "
      f"{'DA' if kriterijum else 'NE'}")


def broj(x):
    return float(x.replace(",", ".")) if x.strip() else None


print("\nPerfMon (prosek / najvise)")
for s in SLUCAJEVI:
    for n in ("mirno", "u10", "u100"):
        Q = collections.defaultdict(list)
        br = 0
        for k in KRUGOVI:
            redovi = list(csv.reader(open(fajl(k, f"{s}_{n}_perfmon.csv"))))
            zaglavlje = [x.split("\\", 3)[-1] for x in redovi[0]]
            for red in redovi[2:]:         # prvi uzorak brojaca po sekundi nije potpun
                if len(red) != len(zaglavlje):
                    continue
                v = {a: broj(b) for a, b in zip(zaglavlje[1:], red[1:])}
                br += 1
                for a in ("Processor(_Total)\\% Processor Time", "System\\Context Switches/sec",
                          "TCPv4\\Segments/sec"):
                    Q[a.split("\\")[1]].append(v[a])
                for p in ("Izvor", "Agregator", "Potrosac"):
                    for c in ("% Processor Time", "Private Bytes", "Thread Count", "Handle Count"):
                        w = [x for a, x in v.items() if a.startswith(f"Process({p}") and a.endswith(c) and x is not None]
                        if w:
                            Q[p + " " + c].append(sum(w) / (1e6 if c == "Private Bytes" else 1))
                    w = [x for a, x in v.items() if a.startswith(f"Thread({p}") and x is not None]
                    if w:
                        Q[p + " kontekst/s"].append(sum(w))
        print(f"{s}/{n} ({br} uzoraka): " + "; ".join(f"{a} {statistics.mean(v):.1f}/{max(v):.1f}" for a, v in Q.items()))

if razlika_grupa or razlika_percentila or not kriterijum:
    sys.exit(1)
