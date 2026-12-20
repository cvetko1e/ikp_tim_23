"""Crta slike za dokumentaciju (D1, D2) kao SVG: dijagram komponenti i primer stabla.

Upotreba: python slike.py   (pravi komponente.svg i stablo.svg pored ovog fajla)
SVG može da se otvori u Visio-u (Datoteka > Otvori) i sačuva kao .vsdx; PNG za dokument
pravi LibreOffice: soffice --headless --convert-to png komponente.svg
"""
import os

AKCENT = "#1f4e79"
BOJE = {
    "nit": ("#dbe8f5", AKCENT),
    "red": ("#fdf0d5", "#b7791f"),
    "struktura": ("#e6f2e6", "#2f6b2f"),
    "program": ("#ffffff", "#555555"),
    "spolja": ("#f2f2f2", "#777777"),
}


class Slika:
    def __init__(self, sirina, visina):
        self.s, self.v = sirina, visina
        self.el = []

    def okvir(self, x, y, w, h, naslov, vrsta="program"):
        f, c = BOJE[vrsta]
        self.el.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="10" fill="{f}" '
                       f'stroke="{c}" stroke-width="2"' + (' stroke-dasharray="6 4"' if vrsta == "spolja" else "") + '/>')
        self.el.append(f'<text x="{x + 12}" y="{y + 24}" font-size="18" font-weight="bold" fill="{c}">{naslov}</text>')

    def kutija(self, x, y, w, h, linije, vrsta="nit"):
        f, c = BOJE[vrsta]
        self.el.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="6" fill="{f}" stroke="{c}" stroke-width="1.6"/>')
        n = len(linije)
        for i, t in enumerate(linije):
            vel, deb = (15, "bold") if i == 0 else (12.5, "normal")
            yy = y + h / 2 + (i - (n - 1) / 2) * 17 + 5
            self.el.append(f'<text x="{x + w / 2}" y="{yy}" font-size="{vel}" font-weight="{deb}" '
                           f'text-anchor="middle" fill="#1a1a1a">{t}</text>')
        return (x, y, w, h)

    def strelica(self, tacke, oznaka="", poz=None, sidro="middle", isprekidana=False, obe=False):
        d = " ".join(f"{'M' if i == 0 else 'L'}{x},{y}" for i, (x, y) in enumerate(tacke))
        crta = 'stroke-dasharray="5 4" ' if isprekidana else ""
        pocetak = 'marker-start="url(#rep)" ' if obe else ""
        self.el.append(f'<path d="{d}" fill="none" stroke="#333" stroke-width="1.5" {crta}{pocetak}'
                       'marker-end="url(#vrh)"/>')
        if oznaka:
            if poz is None:
                (x1, y1), (x2, y2) = tacke[len(tacke) // 2 - 1], tacke[len(tacke) // 2]
                poz = ((x1 + x2) / 2, (y1 + y2) / 2 - 6)
            for i, red in enumerate(oznaka.split("|")):
                self.el.append(f'<text x="{poz[0]}" y="{poz[1] + i * 14}" font-size="11.5" text-anchor="{sidro}" '
                               f'fill="#333" font-style="italic">{red}</text>')

    def sacuvaj(self, ime):
        zag = (f'<svg xmlns="http://www.w3.org/2000/svg" width="{self.s}" height="{self.v}" '
               f'viewBox="0 0 {self.s} {self.v}" font-family="Arial, Helvetica, sans-serif">'
               '<defs><marker id="vrh" markerWidth="10" markerHeight="8" refX="9" refY="4" orient="auto">'
               '<path d="M0,0 L10,4 L0,8 z" fill="#333"/></marker>'
               '<marker id="rep" markerWidth="10" markerHeight="8" refX="1" refY="4" orient="auto">'
               '<path d="M10,0 L0,4 L10,8 z" fill="#333"/></marker></defs>'
               f'<rect width="{self.s}" height="{self.v}" fill="white"/>')
        with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), ime), "w", encoding="utf-8") as f:
            f.write(zag + "\n".join(self.el) + "</svg>\n")


def komponente():
    s = Slika(1640, 1010)
    # Potrošač i podređeni agregator (levo)
    s.okvir(20, 60, 300, 380, "Potrošač.exe (Data source)")
    ur = s.kutija(45, 105, 250, 110, ["T_uredjaj × N", "registracija, POWER_REQ,", "čita odgovore i REVOKE,", "RELEASE posle držanja"])
    s.kutija(45, 245, 250, 90, ["Glavna nit", "zajednički start, q / Ctrl+C,", "čeka niti u grupama do 64"])
    s.kutija(45, 355, 250, 65, ["Izveštaj i CSV", "p50 / p95 / p99, provera"], "struktura")
    s.okvir(20, 470, 300, 140, "Podređeni agregator", "spolja")
    for i, t in enumerate(["isti Agregator.exe; povezuje se kao", "uređaj, sa istim porukama", "(iste strelice), i šalje STATUS naviše"]):
        s.el.append(f'<text x="40" y="{525 + i * 18}" font-size="13" fill="#444">{t}</text>')

    # Agregator (sredina)
    s.okvir(360, 20, 900, 970, "Agregator.exe (koren, region, podregion)")
    ta = s.kutija(390, 70, 180, 60, ["T_accept", "accept(), buđenje T_io"])
    rs = s.kutija(390, 175, 180, 60, ["Red novih soketa", "po T_io, CS"], "red")
    tio = s.kutija(390, 280, 180, 85, ["T_io × k", "select(): do 63 veze", "+ UDP soket za buđenje"])
    rx = s.kutija(390, 410, 180, 60, ["Kružni bafer po vezi", "4 KB, cele poruke"], "struktura")
    tt = s.kutija(640, 70, 180, 60, ["T_tajmer", "TICK na 100 ms"])
    ul = s.kutija(640, 280, 180, 85, ["Ulazni red", "Red: CS + 2 CV,", "mesto za SHUTDOWN"], "red")
    tr = s.kutija(1040, 70, 190, 85, ["T_roditelj", "connect + REGISTER,", "razmak ≥ 1 s"])
    tob = s.kutija(900, 270, 330, 105, ["T_obrada (A4, A5)", "jedina menja stanje: B, H, U, R, W", "invarijanta posle svakog događaja"])
    s.kutija(900, 405, 330, 150, ["Stanje obrade", "HM1 soket → klijent", "HM2 (veza, req_id) → odobreno", "HM3 up_req_id → upit naviše",
                                  "lista čekanja (FIFO), karantin 2 s", "trag zahteva (--trag)"], "struktura")
    iz = s.kutija(640, 600, 180, 85, ["Izlazni red", "Red: CS + 2 CV"], "red")
    ts = s.kutija(390, 600, 180, 85, ["T_send", "neblokirajući send(),", "PREKINI / ZATVORI"])
    tb = s.kutija(390, 730, 180, 75, ["Izlazni bafer po vezi", "HashMap soket → veza", "> 64 KB ili 5 s: spor"], "struktura")
    gn = s.kutija(640, 860, 300, 95, ["Glavna nit", "q / Ctrl+C → stop event, SHUTDOWN,", "čeka sve niti, završno stanje i trag"])

    # Roditelj i Izvor (desno)
    s.okvir(1300, 60, 320, 120, "Roditelj (agregator ili Izvor)", "spolja")
    s.el.append('<text x="1320" y="115" font-size="13" fill="#444">za koren je roditelj Izvor;</text>')
    s.el.append('<text x="1320" y="133" font-size="13" fill="#444">za region i podregion drugi agregator</text>')
    s.okvir(1300, 300, 320, 420, "Izvor.exe (Data destination)")
    tp = s.kutija(1325, 345, 270, 105, ["T_prijem", "select() sa timeout-om: koren,", "odobravanje, karantin, STATUS"])
    s.kutija(1325, 480, 270, 85, ["HashMap id → čvor + stablo", "prvo dete, sledeći brat; CS"], "struktura")
    s.kutija(1325, 600, 270, 85, ["T_ispis", "stablo jednom u sekundi,", "„nedostupan“ posle 3 s"])

    # Tokovi: klijenti (uređaji i podređeni agregatori)
    s.strelica([(295, 140), (390, 100)], "connect", poz=(340, 108), isprekidana=True)
    s.strelica([(295, 185), (390, 300)], "REGISTER,|POWER_REQ,|RELEASE", poz=(352, 222))
    s.strelica([(390, 625), (300, 400)], "REGISTER_ACK,|POWER_RESP,|REVOKE", poz=(395, 500), sidro="start")
    # unutar Agregatora
    s.strelica([(480, 130), (480, 175)])
    s.strelica([(480, 235), (480, 280)], "nove veze|+ buđenje", poz=(474, 255), sidro="end")
    s.strelica([(480, 365), (480, 410)])
    s.strelica([(570, 440), (598, 440), (598, 345), (640, 345)], "cele|poruke", poz=(612, 410))
    s.strelica([(570, 300), (640, 300)], "DISCONNECT,|PARENT_DOWN/UP", poz=(605, 266))
    s.strelica([(730, 130), (730, 280)], "TICK", poz=(738, 200), sidro="start")
    s.strelica([(820, 322), (900, 322)])
    s.strelica([(1230, 330), (1246, 330), (1246, 640), (820, 640)],
               "odgovori, upiti naviše, STATUS,|REVOKE, ZATVORI, PREKINI", poz=(1040, 612))
    s.strelica([(640, 642), (570, 642)])
    s.strelica([(480, 685), (480, 730)])
    s.strelica([(640, 905), (620, 905), (620, 365), (640, 365)], "SHUTDOWN", poz=(626, 840), sidro="start")
    # T_roditelj
    s.strelica([(1180, 270), (1180, 155)], "ponovo poveži, 2 s|posle PARENT_DOWN", poz=(1188, 205), sidro="start")
    s.strelica([(1040, 125), (570, 205)], "soket ka roditelju", poz=(860, 150))
    s.strelica([(1080, 155), (1080, 190), (860, 190), (860, 615), (820, 615)], "REGISTER", poz=(960, 184))
    s.strelica([(1230, 100), (1300, 100)], "connect", poz=(1265, 92), isprekidana=True)
    # roditelj
    s.strelica([(560, 685), (560, 712), (1278, 712), (1278, 165), (1300, 165)],
               "REGISTER, POWER_REQ, RELEASE, STATUS (naviše)", poz=(920, 706))
    s.strelica([(1310, 180), (1310, 245), (555, 245), (555, 280)],
               "REGISTER_ACK, POWER_RESP, REVOKE (od roditelja)", poz=(1000, 239))
    s.strelica([(1460, 180), (1460, 345)], "kada je roditelj Izvor", poz=(1468, 265), sidro="start", isprekidana=True)
    s.strelica([(1460, 450), (1460, 480)])
    s.strelica([(1460, 565), (1460, 600)])
    s.sacuvaj("komponente.svg")


def stablo():
    s = Slika(1000, 660)

    def cvor(x, y, w, linije, vrsta="nit"):
        return s.kutija(x, y, w, 70, linije, vrsta)

    cvor(370, 20, 260, ["Izvor (ID 0)", "Data destination, port 6000"], "spolja")
    cvor(370, 140, 260, ["Koren (država), ID 1", "B = 600 kW, port 6001"])
    cvor(110, 270, 260, ["Region 1, ID 2", "B = 250 kW, port 6002"])
    cvor(630, 270, 260, ["Region 2, ID 3", "B = 300 kW, port 6003"])
    cvor(630, 400, 260, ["Podregion, ID 4", "B = 200 kW, port 6004"])
    cvor(110, 400, 260, ["Potrošač, prva grupa", "uređaji 1000–1049"], "struktura")
    cvor(630, 530, 260, ["Potrošač, druga grupa", "uređaji 1050–1099"], "struktura")
    for a, b in [((500, 140), (500, 90)), ((420, 210), (260, 270)), ((580, 210), (740, 270)),
                 ((760, 340), (760, 400)), ((240, 400), (240, 340)), ((760, 530), (760, 470))]:
        s.strelica([a, b], obe=True)
    for i, t in enumerate(["Obe grupe uređaja su u jednom procesu Potrošača", "(--agregator i --agregator2),",
                           "pa sve niti kreću istovremeno."]):
        s.el.append(f'<text x="110" y="{525 + i * 18}" font-size="13" fill="#444">{t}</text>')
    s.sacuvaj("stablo.svg")


def rokovi():
    """D3: rok se nosi u poruci i na svakom nivou skraćuje za 300 ms."""
    s = Slika(1060, 130)
    imena = ["Uređaj", "Podregion", "Region 2", "Koren", "Izvor"]
    roks = ["5.000 ms", "4.700 ms", "4.400 ms", "4.100 ms"]
    for i, ime in enumerate(imena):
        s.kutija(20 + i * 210, 35, 150, 60, [ime], "spolja" if ime == "Izvor" else "nit")
    for i, r in enumerate(roks):
        x1, x2 = 170 + i * 210, 230 + i * 210
        s.strelica([(x1, 65), (x2, 65)], r, poz=((x1 + x2) / 2, 55))
    s.sacuvaj("d3_rokovi.svg")


def karantin():
    """D3: snaga prekinute veze ostaje u U roditelja još 2 s (karantin)."""
    s = Slika(1000, 640)
    uc = {"U1": 120, "R1": 370, "K": 620, "R2": 870}
    naz = {"U1": ["Uređaj u Regionu 1"], "R1": ["Region 1"], "K": ["Koren, B = 100 kW"], "R2": ["Region 2"]}
    for k, x in uc.items():
        s.kutija(x - 105, 15, 210, 50, naz[k], "nit")
        s.el.append(f'<line x1="{x}" y1="65" x2="{x}" y2="625" stroke="#999" stroke-width="1.2" stroke-dasharray="4 4"/>')

    def beleska(x1, x2, y, tekst):
        s.el.append(f'<rect x="{x1}" y="{y}" width="{x2 - x1}" height="30" rx="4" fill="#fdf0d5" stroke="#b7791f"/>')
        s.el.append(f'<text x="{(x1 + x2) / 2}" y="{y + 20}" font-size="13" text-anchor="middle">{tekst}</text>')

    beleska(20, 720, 85, "uređaj drži svih 100 kW")
    s.strelica([(370, 150), (615, 150)], "veza puca", poz=(492, 142), isprekidana=True)
    s.el.append('<text x="604" y="156" font-size="16" fill="#b00" font-weight="bold">✕</text>')
    s.strelica([(370, 200), (125, 200)], "REVOKE", poz=(247, 192))
    beleska(20, 230, 220, "prestaje da troši")
    beleska(520, 720, 270, "100 kW u karantinu, i dalje u U")
    s.strelica([(870, 340), (625, 340)], "traži 100 kW", poz=(747, 332))
    s.strelica([(620, 385), (865, 385)], "odbijeno (BUDZET)", poz=(742, 377))
    beleska(500, 740, 425, "posle 2 s snaga je slobodna")
    s.strelica([(870, 500), (625, 500)], "traži 100 kW", poz=(747, 492))
    s.strelica([(620, 545), (865, 545)], "odobreno", poz=(742, 537))
    s.sacuvaj("d3_karantin.svg")


if __name__ == "__main__":
    komponente()
    stablo()
    rokovi()
    karantin()
