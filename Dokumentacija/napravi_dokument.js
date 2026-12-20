// Pravi objedinjenu dokumentaciju (DOCX) iz šest Markdown poglavlja u ovom folderu.
// Potreban je npm paket docx:  npm install docx
// Upotreba:  node napravi_dokument.js            -> IKP_Projekat23_Dokumentacija.docx
// PDF:       soffice --headless --convert-to pdf IKP_Projekat23_Dokumentacija.docx
const fs = require("fs");
const path = require("path");
const {
  Document, Packer, Paragraph, TextRun, HeadingLevel, Table, TableRow, TableCell, WidthType,
  ShadingType, BorderStyle, AlignmentType, ImageRun, Footer, PageNumber, LevelFormat, PageBreak, LineRuleType,
} = require("docx");

const DIR = __dirname;
const POGLAVLJA = ["1_uvod.md", "2_dizajn.md", "3_strukture_podataka.md", "4_rezultati_testiranja.md",
  "5_zakljucak.md", "6_potencijalna_unapredjenja.md"];
const IZLAZ = path.join(DIR, "IKP_Projekat23_Dokumentacija.docx");
const FONT = "Arial";
const SIRINA = 9026;              // A4 (11906) minus margine 2 x 1440, u DXA
const SIRINA_PX = 600;            // najveća širina slike
const AKCENT = "1F4E79";

// ---- delovi teksta: **podebljano**, `kod`, *kurziv* ----
function runovi(tekst, osnova = {}) {
  const out = [];
  tekst = tekst.replace(/\[([^\]]+)\]\([^)]+\)/g, "$1");
  const re = /(\*\*[^*]+\*\*|`[^`]+`|\*[^*]+\*)/g;
  let i = 0, m;
  while ((m = re.exec(tekst)) !== null) {
    if (m.index > i) out.push(new TextRun({ text: tekst.slice(i, m.index), font: FONT, ...osnova }));
    const t = m[0];
    if (t.startsWith("**")) out.push(new TextRun({ text: t.slice(2, -2), bold: true, font: FONT, ...osnova }));
    else if (t.startsWith("`")) out.push(new TextRun({ text: t.slice(1, -1), font: "Consolas", size: 19, ...osnova }));
    else out.push(new TextRun({ text: t.slice(1, -1), italics: true, font: FONT, ...osnova }));
    i = m.index + t.length;
  }
  if (i < tekst.length) out.push(new TextRun({ text: tekst.slice(i), font: FONT, ...osnova }));
  return out;
}

function pngVelicina(fajl) {
  const b = fs.readFileSync(fajl);
  return { w: b.readUInt32BE(16), h: b.readUInt32BE(20), podaci: b };
}

function tabela(redovi) {
  const celije = redovi.map((r) => r.replace(/^\|/, "").replace(/\|$/, "").split("|").map((c) => c.trim()));
  const zaglavlje = celije[0];
  const telo = celije.slice(2);           // drugi red je |-|-|
  const n = zaglavlje.length;
  // širine kolona po najdužem tekstu, uz donju granicu
  const duz = Array.from({ length: n }, (_, j) =>
    Math.max(6, ...[zaglavlje, ...telo].map((r) => Math.min(60, (r[j] || "").replace(/[*`]/g, "").length))));
  const zbir = duz.reduce((a, b) => a + b, 0);
  const sirine = duz.map((d) => Math.floor((d / zbir) * SIRINA));
  sirine[n - 1] += SIRINA - sirine.reduce((a, b) => a + b, 0);
  const ivica = { style: BorderStyle.SINGLE, size: 4, color: "A6A6A6" };
  const ivice = { top: ivica, bottom: ivica, left: ivica, right: ivica };
  const red = (r, glava) => new TableRow({
    tableHeader: glava,
    children: Array.from({ length: n }, (_, j) => new TableCell({
      width: { size: sirine[j], type: WidthType.DXA },
      borders: ivice,
      shading: glava ? { type: ShadingType.CLEAR, color: "auto", fill: "DCE6F1" } : undefined,
      margins: { top: 50, bottom: 50, left: 90, right: 90 },
      children: [new Paragraph({ spacing: { before: 0, after: 0 },
        children: runovi(r[j] || "", { size: 18, bold: glava || undefined }) })],
    })),
  });
  return new Table({ width: { size: SIRINA, type: WidthType.DXA }, columnWidths: sirine,
    rows: [red(zaglavlje, true), ...telo.map((r) => red(r, false))] });
}

let instanca = 0;      // svaka numerisana lista počinje od 1

// <!-- ukljuci: putanja | od=## 1. | do=# Rezultati | broj=2.10 | bez_naslova | slike=a.png:natpis;b.png:natpis -->
// Uzima deo drugog Markdown fajla (od naslova "od" do naslova "do"), izbacuje naslove prvog nivoa i
// interne napomene ("> **Nacrt", "> **Pre predaje"), naslove "## N. X" prenumeriše u "### broj.N. X",
// "### X" spušta na "#### X", a Mermaid blokove redom zamenjuje slikama.
function ukljuci(direktiva) {
  const delovi = direktiva.split("|").map((d) => d.trim());
  const op = {};
  for (const d of delovi.slice(1)) {
    const i = d.indexOf("=");
    op[i < 0 ? d : d.slice(0, i).trim()] = i < 0 ? true : d.slice(i + 1).trim();
  }
  const sve = fs.readFileSync(path.join(DIR, delovi[0]), "utf8").replace(/\r/g, "").split("\n");
  let od = op.od ? sve.findIndex((l) => l.startsWith(op.od)) : 0;
  if (od < 0) throw new Error(`nema "${op.od}" u ${delovi[0]}`);
  let doo = op.do ? sve.findIndex((l, i) => i > od && l.startsWith(op.do)) : sve.length;
  if (doo < 0) doo = sve.length;
  const slike = (op.slike || "").split(";").filter(Boolean).map((x) => x.split(":"));
  const out = [];
  let prvi = true;
  for (let i = od; i < doo; i++) {
    const l = sve[i];
    if (/^# /.test(l)) continue;
    if (/^> \*\*(Nacrt|Pre predaje)/.test(l)) {
      while (i + 1 < doo && sve[i + 1].startsWith(">")) i++;
      continue;
    }
    if (l.startsWith("```mermaid")) {
      while (i + 1 < doo && !sve[i + 1].startsWith("```")) i++;
      i++;
      const [slika, natpis] = slike.shift() || [];
      if (slika) out.push(`![${natpis || ""}](${slika})`);
      continue;
    }
    const n = l.match(/^## (\d+)\. (.*)$/);
    if (n || l.startsWith("## ")) {
      if (op.bez_naslova && prvi) { prvi = false; continue; }
      prvi = false;
      out.push(n && op.broj ? `### ${op.broj}.${n[1]}. ${n[2]}` : "#" + l);
      continue;
    }
    if (l.startsWith("### ")) { out.push("#" + l); continue; }
    out.push(l);
  }
  return out;
}

function poglavlje(fajl) {
  let uListi = false;
  const linije = [];
  let github = false;   // tekst između <!-- github --> i <!-- /github --> je samo za GitHub
  for (const l of fs.readFileSync(path.join(DIR, fajl), "utf8").replace(/\r/g, "").split("\n")) {
    if (l.trim() === "<!-- github -->") { github = true; continue; }
    if (l.trim() === "<!-- /github -->") { github = false; continue; }
    if (github) continue;
    const m = l.match(/^<!-- ukljuci: (.*) -->$/);
    if (m) linije.push(...ukljuci(m[1])); else linije.push(l);
  }
  const out = [];
  let i = 0;
  const pasus = (tekst, opcije = {}) => new Paragraph({ spacing: { after: 120 }, ...opcije, children: runovi(tekst) });
  while (i < linije.length) {
    const l = linije[i];
    if (l.trim() === "") { i++; continue; }
    if (!/^(\s*)\d+\.\s/.test(l)) uListi = false;
    if (l.startsWith("# ")) { out.push(new Paragraph({ heading: HeadingLevel.HEADING_1, children: [new TextRun(l.slice(2))] })); i++; continue; }
    if (l.startsWith("## ")) { out.push(new Paragraph({ heading: HeadingLevel.HEADING_2, children: [new TextRun(l.slice(3))] })); i++; continue; }
    if (l.startsWith("#### ")) { out.push(new Paragraph({ heading: HeadingLevel.HEADING_4, children: [new TextRun(l.slice(5))] })); i++; continue; }
    if (l.startsWith("### ")) { out.push(new Paragraph({ heading: HeadingLevel.HEADING_3, children: [new TextRun(l.slice(4))] })); i++; continue; }
    if (l.startsWith("```")) {
      i++;
      while (i < linije.length && !linije[i].startsWith("```")) {
        out.push(new Paragraph({ spacing: { after: 0 }, shading: { type: ShadingType.CLEAR, color: "auto", fill: "F2F2F2" },
          children: [new TextRun({ text: linije[i] || " ", font: "Consolas", size: 18 })] }));
        i++;
      }
      i++; out.push(new Paragraph({ spacing: { after: 80 }, children: [] }));
      continue;
    }
    const slika = l.match(/^!\[([^\]]*)\]\(([^)]+)\)/);
    if (slika) {
      const { w, h, podaci } = pngVelicina(path.join(DIR, slika[2]));
      const sw = Math.min(SIRINA_PX, w);
      out.push(new Paragraph({ alignment: AlignmentType.CENTER,
        spacing: { before: 120, after: 60, line: 240, lineRule: LineRuleType.AUTO }, keepNext: true,
        children: [new ImageRun({ type: "png", data: podaci, transformation: { width: sw, height: Math.round(h * sw / w) },
          altText: { title: slika[1], description: slika[1], name: path.basename(slika[2]) } })] }));
      out.push(new Paragraph({ alignment: AlignmentType.CENTER, spacing: { after: 200 },
        children: [new TextRun({ text: slika[1], italics: true, size: 18, font: FONT, color: "404040" })] }));
      i++; continue;
    }
    if (l.startsWith("|")) {
      const r = [];
      while (i < linije.length && linije[i].startsWith("|")) r.push(linije[i++]);
      out.push(tabela(r));
      out.push(new Paragraph({ spacing: { after: 120 }, children: [] }));
      continue;
    }
    if (l.startsWith(">")) {
      const t = [];
      while (i < linije.length && linije[i].startsWith(">")) t.push(linije[i++].replace(/^>\s?/, ""));
      out.push(new Paragraph({ spacing: { before: 60, after: 160 }, indent: { left: 240, right: 240 },
        shading: { type: ShadingType.CLEAR, color: "auto", fill: "FFF4D6" },
        border: { left: { style: BorderStyle.SINGLE, size: 18, color: "B7791F", space: 8 } },
        children: runovi(t.join(" ")) }));
      continue;
    }
    const lista = l.match(/^(\s*)(-|\d+\.)\s+(.*)$/);
    if (lista) {
      const numerisana = /\d/.test(lista[2]);
      let tekst = lista[3];
      i++;
      while (i < linije.length && /^\s{2,}\S/.test(linije[i]) && !/^\s*(-|\d+\.)\s/.test(linije[i])) tekst += " " + linije[i++].trim();
      if (numerisana && !uListi) { instanca++; uListi = true; }
      out.push(new Paragraph({ numbering: numerisana ? { reference: "brojevi", level: 0, instance: instanca }
        : { reference: "tacke", level: 0 },
        spacing: { after: 60 }, children: runovi(tekst) }));
      continue;
    }
    const t = [l];
    i++;
    while (i < linije.length && linije[i].trim() !== "" && !/^(#|\||>|!\[|```|\s*(-|\d+\.)\s)/.test(linije[i])) t.push(linije[i++]);
    out.push(pasus(t.join(" ").trim()));
  }
  return out;
}

function naslovna() {
  const p = (t, o = {}) => new Paragraph({ alignment: AlignmentType.CENTER, spacing: { after: 160 }, ...o,
    children: [new TextRun({ text: t, font: FONT, ...(o.run || {}) })] });
  return [
    new Paragraph({ spacing: { before: 2600 }, children: [] }),
    p("Industrijski komunikacioni protokoli 2026/27", { run: { size: 24, color: "595959" } }),
    p("Projekat 23", { run: { size: 28, color: AKCENT, bold: true } }),
    p("Agregator – raspoređivač snage", { run: { size: 48, bold: true, color: AKCENT }, spacing: { after: 400 } }),
    p("Dokumentacija", { run: { size: 32 } }),
    new Paragraph({ spacing: { before: 1600 }, children: [] }),
    p("Tim 23: Konstantin i Aleksa", { run: { size: 24 } }),
    p("decembar 2026.", { run: { size: 22, color: "595959" } }),
    new Paragraph({ children: [new PageBreak()] }),
    new Paragraph({ heading: HeadingLevel.HEADING_1, children: [new TextRun("Sadržaj")] }),
    ...["1. Uvod", "2. Dizajn", "3. Strukture podataka", "4. Rezultati testiranja", "5. Zaključak",
      "6. Potencijalna unapređenja"].map((t) => new Paragraph({ spacing: { after: 100 },
      children: [new TextRun({ text: t, font: FONT, size: 24 })] })),
  ];
}

const deca = [...naslovna()];
for (const f of POGLAVLJA) {
  deca.push(new Paragraph({ children: [new PageBreak()] }));
  deca.push(...poglavlje(f));
}

const doc = new Document({
  creator: "Tim 23", title: "IKP – Projekat 23: Agregator – raspoređivač snage",
  styles: {
    default: { document: { run: { font: FONT, size: 21 }, paragraph: { spacing: { line: 276, lineRule: LineRuleType.AUTO } } } },
    paragraphStyles: [
      { id: "Heading1", name: "Heading 1", basedOn: "Normal", next: "Normal", quickFormat: true,
        run: { font: FONT, size: 34, bold: true, color: AKCENT },
        paragraph: { spacing: { before: 120, after: 240 }, keepNext: true, outlineLevel: 0 } },
      { id: "Heading2", name: "Heading 2", basedOn: "Normal", next: "Normal", quickFormat: true,
        run: { font: FONT, size: 26, bold: true, color: AKCENT },
        paragraph: { spacing: { before: 280, after: 120 }, keepNext: true, outlineLevel: 1 } },
      { id: "Heading3", name: "Heading 3", basedOn: "Normal", next: "Normal", quickFormat: true,
        run: { font: FONT, size: 22, bold: true },
        paragraph: { spacing: { before: 200, after: 100 }, keepNext: true, outlineLevel: 2 } },
      { id: "Heading4", name: "Heading 4", basedOn: "Normal", next: "Normal", quickFormat: true,
        run: { font: FONT, size: 21, bold: true, italics: true },
        paragraph: { spacing: { before: 160, after: 80 }, keepNext: true, outlineLevel: 3 } },
    ],
  },
  numbering: { config: [
    { reference: "tacke", levels: [{ level: 0, format: LevelFormat.BULLET, text: "•", alignment: AlignmentType.LEFT,
      style: { paragraph: { indent: { left: 540, hanging: 270 } } } }] },
    { reference: "brojevi", levels: [{ level: 0, format: LevelFormat.DECIMAL, text: "%1.", alignment: AlignmentType.LEFT,
      style: { paragraph: { indent: { left: 540, hanging: 300 } } } }] },
  ] },
  sections: [{
    properties: { page: { size: { width: 11906, height: 16838 }, margin: { top: 1300, bottom: 1300, left: 1440, right: 1440 } } },
    footers: { default: new Footer({ children: [new Paragraph({ alignment: AlignmentType.CENTER,
      children: [new TextRun({ children: ["IKP – Projekat 23   ·   ", PageNumber.CURRENT], size: 16, color: "808080", font: FONT })] })] }) },
    children: deca,
  }],
});

Packer.toBuffer(doc).then((b) => { fs.writeFileSync(IZLAZ, b); console.log("upisano:", IZLAZ); });
