#!/usr/bin/env python3
"""Gera docs/Querylab.pdf com dados reais do projeto.

Os numeros dos graficos vêm do motor em C (build/querylab-stats), do git e do ROADMAP.md.
Os graficos sao SVG escritos aqui (sem bibliotecas); o PDF sai do Chrome em modo headless.
Uso: make pdf
"""
import datetime
import html
import json
import math
import os
import re
import shutil
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT_HTML = os.path.join(ROOT, "build", "querylab.html")
OUT_PDF = os.path.join(ROOT, "docs", "Querylab.pdf")

# ---- edita aqui o que queres dizer sobre ti ---------------------------------
ABOUT = {
    "name": "Tomás",
    "line": "Estudante de Informática",
    "bio": (
        "Gosto de perceber como as coisas funcionam por dentro, e as bases de dados e o C são "
        "duas das minhas partes preferidas do curso. Este projeto nasceu para juntar as duas "
        "e, de caminho, começar a construir um portfólio a sério antes de acabar o curso."
    ),
}
# ------------------------------------------------------------------------------

BLUE, PURPLE, ORANGE, GREEN, PINK, GRAY = "#3b6fe0", "#8a5be0", "#e07a3b", "#1f9d6b", "#d4497f", "#9a978f"
PHASE_COLORS = [BLUE, PURPLE, ORANGE, GREEN, PINK]
esc = html.escape

SAMPLE_SQL = """SELECT u.name, o.total
FROM users u
JOIN orders o ON u.id = o.user_id
WHERE o.total > 900
  AND (age = 30 OR city = 'Porto')
ORDER BY o.total DESC
LIMIT 10;"""


def run(cmd, **kw):
    return subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True, **kw).stdout


# ------------------------------------------------------------------ dados
def load_data():
    exe = os.path.join(ROOT, "build", "querylab-stats")
    if not os.path.exists(exe):
        subprocess.run(["make", "stats"], cwd=ROOT, check=True, capture_output=True)
    stats = json.loads(run([exe]))

    files = [f for f in run(["git", "ls-files"]).split("\n") if f]
    loc = {"Motor em C": 0, "Testes em C": 0, "Interface web": 0, "Ferramentas": 0}
    for f in files:
        if not re.search(r"\.(c|h|js|html|css)$", f):
            continue
        n = len(open(os.path.join(ROOT, f), encoding="utf-8").read().split("\n"))
        if f.startswith("engine/tests/"):
            loc["Testes em C"] += n
        elif f.startswith("engine/"):
            loc["Motor em C"] += n
        elif f.startswith("web/"):
            loc["Interface web"] += n
        elif f.startswith("tools/"):
            loc["Ferramentas"] += n

    commits = []
    for line in run(["git", "log", "--reverse", "--pretty=format:%h\x1f%s\x1f%cs"]).split("\n"):
        if line:
            h, s, d = line.split("\x1f")
            commits.append((h, s, d))

    phases, cur = [], None
    for line in open(os.path.join(ROOT, "ROADMAP.md"), encoding="utf-8"):
        h = re.match(r"^##\s+(.*)$", line)
        t = re.match(r"^- \[( |x)\]\s+(.*)$", line, re.I)
        if h:
            cur = {"title": re.sub(r"^Fase\s+\d+:\s*", "", h.group(1)), "items": []}
            phases.append(cur)
        elif t and cur is not None:
            cur["items"].append((t.group(1).lower() == "x", t.group(2)))
    phases = [p for p in phases if p["items"]]
    return stats, loc, commits, phases


# ------------------------------------------------------------- graficos SVG
def lscale(v, lo, hi, a, b):
    return a + (math.log10(v) - math.log10(lo)) / (math.log10(hi) - math.log10(lo)) * (b - a)


def fmt_n(n):
    if n >= 1_000_000:
        return f"{n/1_000_000:g} M"
    if n >= 1000:
        return f"{n/1000:g} mil"
    return f"{n:g}"


def chart_btree(rows):
    W, H, L, R, T, B = 640, 238, 64, 24, 20, 48
    xs = lambda n: lscale(n, 1, 1e5, L, W - R)
    ys = lambda v: lscale(max(v, 1), 1, 1e5, H - B, T)
    s = [f'<svg viewBox="0 0 {W} {H}" class="chart" role="img" aria-label="Nós visitados por pesquisa">']
    for v in [1, 10, 100, 1000, 10000, 100000]:
        y = ys(v)
        s.append(f'<line x1="{L}" x2="{W-R}" y1="{y:.1f}" y2="{y:.1f}" class="grid"/>')
        s.append(f'<text x="{L-8}" y="{y+4:.1f}" class="ax" text-anchor="end">{fmt_n(v)}</text>')
    for n in [1, 10, 100, 1000, 10000, 100000]:
        x = xs(n)
        s.append(f'<line x1="{x:.1f}" x2="{x:.1f}" y1="{T}" y2="{H-B}" class="grid"/>')
        s.append(f'<text x="{x:.1f}" y="{H-B+18}" class="ax" text-anchor="middle">{fmt_n(n)}</text>')
    s.append(f'<text x="{(L+W-R)/2}" y="{H-8}" class="axl" text-anchor="middle">número de chaves guardadas</text>')
    s.append(f'<text x="14" y="{(T+H-B)/2}" class="axl" text-anchor="middle" transform="rotate(-90 14 {(T+H-B)/2})">nós visitados por pesquisa</text>')
    lin = [(xs(r["n"]), ys(max(r["n"] / 2, 1))) for r in rows]
    bt = [(xs(r["n"]), ys(r["height"])) for r in rows]
    for pts, col in ((lin, ORANGE), (bt, BLUE)):
        s.append(f'<polyline points="{" ".join(f"{x:.1f},{y:.1f}" for x, y in pts)}" fill="none" stroke="{col}" stroke-width="3" stroke-linejoin="round"/>')
        for x, y in pts:
            s.append(f'<circle cx="{x:.1f}" cy="{y:.1f}" r="3.6" fill="{col}"/>')
    last = rows[-1]
    s.append(f'<text x="{bt[-1][0]-8:.1f}" y="{bt[-1][1]-12:.1f}" class="lab" fill="{BLUE}" text-anchor="end">B-Tree: {last["height"]} nós</text>')
    s.append(f'<text x="{lin[-1][0]-8:.1f}" y="{lin[-1][1]-12:.1f}" class="lab" fill="{ORANGE}" text-anchor="end">{fmt_n(last["n"]/2)} nós (ler tudo)</text>')
    s.append(f'<g transform="translate({L+14},{T+6})"><rect width="238" height="46" rx="8" class="legend"/>'
             f'<circle cx="16" cy="15" r="5" fill="{ORANGE}"/><text x="30" y="19" class="lab2">Ler a tabela toda (em média n/2)</text>'
             f'<circle cx="16" cy="33" r="5" fill="{BLUE}"/><text x="30" y="37" class="lab2">Procurar na B-Tree (altura)</text></g>')
    s.append("</svg>")
    return "".join(s)


def chart_planner(cases):
    W, L, R, rowh, T = 640, 180, 70, 54, 28
    H = T + rowh * len(cases) + 34
    mx = max(max(c["cost_plain"], c["cost_idx"]) for c in cases)
    sx = lambda v: (W - L - R) * v / mx
    s = [f'<svg viewBox="0 0 {W} {H}" class="chart" role="img" aria-label="Custo dos planos com e sem índices">']
    for i, c in enumerate(cases):
        y = T + i * rowh
        s.append(f'<text x="{L-12}" y="{y+22}" class="lab2" text-anchor="end" font-weight="600">{esc(c["label"])}</text>')
        s.append(f'<text x="{L-12}" y="{y+37}" class="ax" text-anchor="end">{esc(c["index"])}</text>')
        for j, (v, col) in enumerate(((c["cost_plain"], GRAY), (c["cost_idx"], BLUE))):
            yy = y + 6 + j * 19
            s.append(f'<rect x="{L}" y="{yy}" width="{max(sx(v), 2):.1f}" height="15" rx="4" fill="{col}"/>')
            s.append(f'<text x="{L+max(sx(v),2)+6:.1f}" y="{yy+12}" class="lab2">{v:,.1f}'.replace(",", " ") + "</text>")
    ly = H - 14
    s.append(f'<rect x="{L}" y="{ly-10}" width="12" height="12" rx="3" fill="{GRAY}"/><text x="{L+18}" y="{ly}" class="lab2">sem índices</text>')
    s.append(f'<rect x="{L+120}" y="{ly-10}" width="12" height="12" rx="3" fill="{BLUE}"/><text x="{L+138}" y="{ly}" class="lab2">com índices (o planner escolhe o mais barato)</text>')
    s.append("</svg>")
    return "".join(s)


def chart_loc(loc):
    W, L, R, rowh = 640, 150, 70, 38
    H = rowh * len(loc) + 8
    mx = max(loc.values())
    cols = [BLUE, GREEN, PURPLE, ORANGE]
    s = [f'<svg viewBox="0 0 {W} {H}" class="chart" role="img" aria-label="Linhas de código">']
    for i, (k, v) in enumerate(loc.items()):
        y = 4 + i * rowh
        w = (W - L - R) * v / mx
        s.append(f'<text x="{L-12}" y="{y+19}" class="lab2" text-anchor="end">{esc(k)}</text>')
        s.append(f'<rect x="{L}" y="{y+4}" width="{w:.1f}" height="22" rx="5" fill="{cols[i % 4]}"/>')
        s.append(f'<text x="{L+w+8:.1f}" y="{y+20}" class="lab2">{v}</text>')
    s.append("</svg>")
    return "".join(s)


def box(x, y, w, h, title, sub="", fill="#fff", stroke="#cfcbc2", tcol="#191816"):
    t = f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="10" fill="{fill}" stroke="{stroke}" stroke-width="1.5"/>'
    t += f'<text x="{x+w/2}" y="{y+(h/2-2 if sub else h/2+5)}" text-anchor="middle" class="bt" fill="{tcol}">{title}</text>'
    if sub:
        t += f'<text x="{x+w/2}" y="{y+h/2+16}" text-anchor="middle" class="bs">{sub}</text>'
    return t


def arrow(x1, y1, x2, y2, label=""):
    a = f'<line x1="{x1}" y1="{y1}" x2="{x2}" y2="{y2}" stroke="#8d8a83" stroke-width="2" marker-end="url(#ar)"/>'
    if label:
        a += f'<text x="{(x1+x2)/2}" y="{(y1+y2)/2-7}" text-anchor="middle" class="bs">{label}</text>'
    return a


DEFS = '<defs><marker id="ar" markerWidth="9" markerHeight="9" refX="7" refY="4.5" orient="auto"><path d="M0,0 L9,4.5 L0,9 z" fill="#8d8a83"/></marker></defs>'


def diagram_arch():
    s = [f'<svg viewBox="0 0 640 250" class="chart" role="img" aria-label="Arquitetura">{DEFS}']
    s.append(box(12, 20, 150, 74, "Browser", "visualizadores animados", "#e6edfc", BLUE, "#0c2a6b"))
    s.append(box(245, 20, 150, 74, "Servidor Node", "liga o browser ao motor", "#f1ecfb", PURPLE, "#3a2175"))
    s.append(arrow(162, 57, 245, 57, "HTTP + JSON"))
    s.append(arrow(395, 57, 478, 57, "linhas de texto"))
    s.append(box(478, 20, 150, 74, "Motor em C", "build/querylab-repl", "#e1f5ee", GREEN, "#0b4a36"))
    s.append('<rect x="250" y="126" width="378" height="112" rx="14" fill="#f7f6f2" stroke="#d8d5cc" stroke-dasharray="5 4"/>')
    s.append('<text x="266" y="148" class="bs" font-weight="700">DENTRO DO MOTOR</text>')
    s.append(box(266, 160, 108, 64, "B-Tree", "índice", "#fff", GREEN, "#0b4a36"))
    s.append(box(386, 160, 108, 64, "Parser SQL", "texto → AST", "#fff", ORANGE, "#6b3109"))
    s.append(box(506, 160, 108, 64, "Planner", "AST → plano", "#fff", PINK, "#6b1a3a"))
    s.append(arrow(553, 94, 553, 126))
    s.append(arrow(374, 192, 386, 192))
    s.append(arrow(494, 192, 506, 192))
    s.append('<text x="12" y="150" class="bs">Hoje o motor corre como processo.</text>')
    s.append('<text x="12" y="168" class="bs">No futuro: compilado para WebAssembly</text>')
    s.append('<text x="12" y="186" class="bs">e a correr dentro do próprio browser.</text>')
    s.append("</svg>")
    return "".join(s)


def node(x, y, keys, hl=None, w=34):
    width = len(keys) * w + 12
    t = f'<rect x="{x-width/2}" y="{y}" width="{width}" height="34" rx="9" fill="#f1efe9" stroke="#cfcbc2" stroke-width="1.5"/>'
    for i, k in enumerate(keys):
        cx = x - width / 2 + 6 + i * w
        on = hl is not None and k == hl
        t += f'<rect x="{cx+2}" y="{y+5}" width="{w-4}" height="24" rx="6" fill="{BLUE if on else "#fff"}" stroke="{BLUE if on else "#d8d5cc"}"/>'
        t += f'<text x="{cx+w/2}" y="{y+22}" text-anchor="middle" class="bt" fill="{"#fff" if on else "#191816"}">{k}</text>'
    return t


def diagram_split():
    s = [f'<svg viewBox="0 0 640 190" class="chart" role="img" aria-label="Um split numa B-Tree">{DEFS}']
    for i, label in enumerate(["1. Um nó cheio", "2. Entra o 25 e fica a transbordar", "3. Split: a chave do meio sobe"]):
        s.append(f'<text x="{110+i*210}" y="16" text-anchor="middle" class="bs" font-weight="700">{label}</text>')
    s.append(node(105, 60, [10, 20, 30]))
    s.append(node(315, 60, [10, 20, 25, 30], hl=25))
    s.append(f'<text x="315" y="118" text-anchor="middle" class="bs" fill="{PINK}">4 chaves! o máximo é 3</text>')
    s.append(arrow(185, 77, 232, 77))
    s.append(arrow(400, 77, 440, 77))
    s.append(node(535, 36, [25], hl=25))
    s.append(node(480, 122, [10, 20]))
    s.append(node(590, 122, [30]))
    s.append('<line x1="528" y1="70" x2="490" y2="122" stroke="#8d8a83" stroke-width="2"/>')
    s.append('<line x1="542" y1="70" x2="585" y2="122" stroke="#8d8a83" stroke-width="2"/>')
    s.append("</svg>")
    return "".join(s)


def diagram_parser():
    s = [f'<svg viewBox="0 0 640 250" class="chart" role="img" aria-label="Do texto SQL à árvore">{DEFS}']
    s.append('<text x="12" y="20" class="bs" font-weight="700">O TEXTO</text>')
    s.append('<text x="12" y="42" font-family="DejaVu Sans Mono, monospace" font-size="13">SELECT name FROM users WHERE age &gt; 18</text>')
    s.append(arrow(320, 52, 320, 74))
    s.append('<text x="332" y="68" class="bs">1. tokenizer: parte em peças</text>')
    toks = ["SELECT", "name", "FROM", "users", "WHERE", "age", ">", "18"]
    x = 20
    for t in toks:
        w = 14 + 9 * len(t)
        kw = t in ("SELECT", "FROM", "WHERE")
        s.append(f'<rect x="{x}" y="82" width="{w}" height="26" rx="7" fill="{"#e6edfc" if kw else "#f1efe9"}" stroke="{BLUE if kw else "#cfcbc2"}"/>')
        s.append(f'<text x="{x+w/2}" y="99" text-anchor="middle" font-family="DejaVu Sans Mono, monospace" font-size="12">{esc(t)}</text>')
        x += w + 8
    s.append(arrow(320, 114, 320, 136))
    s.append('<text x="332" y="130" class="bs">2. parser: constrói a árvore (AST)</text>')
    s.append(box(250, 142, 140, 34, "Select", "", "#e1f5ee", GREEN, "#0b4a36"))
    for cx, t, sub in [(110, "items", "name"), (320, "from", "users"), (530, "where", "&gt;")]:
        s.append(f'<line x1="320" y1="176" x2="{cx}" y2="196" stroke="#8d8a83" stroke-width="2"/>')
        s.append(box(cx-62, 196, 124, 30, t, "", "#fff", "#cfcbc2"))
    s.append(f'<text x="110" y="244" text-anchor="middle" class="bs">coluna "name"</text>')
    s.append(f'<text x="320" y="244" text-anchor="middle" class="bs">tabela "users"</text>')
    s.append(f'<text x="530" y="244" text-anchor="middle" class="bs">age &gt; 18</text>')
    s.append("</svg>")
    return "".join(s)


# ----------------------------------------------------------------- pagina
CSS = """
@page { size: A4; margin: 0 }
* { box-sizing: border-box }
html { -webkit-print-color-adjust: exact; print-color-adjust: exact }
body { margin: 0; font-family: 'Inter', 'Noto Sans', sans-serif; color: #191816; font-size: 10.6pt; line-height: 1.55 }
.page { width: 210mm; height: 297mm; padding: 17mm 18mm 15mm; position: relative; overflow: hidden; break-after: page }
.page:last-child { break-after: auto }
.foot { position: absolute; left: 18mm; right: 18mm; bottom: 9mm; display: flex; justify-content: space-between; font-size: 8pt; color: #8b8880 }
h1 { font-size: 27pt; line-height: 1.1; margin: 0 0 4mm; letter-spacing: -0.02em }
h2 { font-size: 19pt; margin: 0 0 2mm; letter-spacing: -0.015em }
h3 { font-size: 11.5pt; margin: 5mm 0 1.5mm }
p { margin: 0 0 3mm }
.tag { display: inline-block; font-size: 8.5pt; font-weight: 600; padding: 1mm 3.2mm; border-radius: 99px; color: #fff; margin-bottom: 3mm; letter-spacing: .04em; text-transform: uppercase }
.cover { padding: 0; background: #0f1218; color: #f2f0ea; display: flex; flex-direction: column; justify-content: space-between }
.cover .top { padding: 24mm 22mm 0 }
.cover .mark { width: 14mm; height: 14mm; border-radius: 4mm; background: linear-gradient(135deg, #6c97ff, #b08cff); margin-bottom: 14mm }
.cover h1 { font-size: 58pt; margin-bottom: 5mm }
.cover .sub { font-size: 17pt; color: #b9b6ad; max-width: 140mm; line-height: 1.35 }
.cover .bottom { padding: 0 22mm 22mm }
.cover .chips span { display: inline-block; border: 1px solid #3a3f4a; border-radius: 99px; padding: 1.2mm 4mm; margin: 0 2mm 2mm 0; font-size: 9.5pt; color: #cfccc3 }
.cover .by { margin-top: 10mm; font-size: 11pt; color: #b9b6ad }
.cover .by b { color: #fff }
.cards { display: grid; grid-template-columns: repeat(3, 1fr); gap: 4mm; margin: 5mm 0 }
.card { border: 1px solid #e1ded6; border-radius: 4mm; padding: 4.5mm; background: #faf9f6 }
.card h3 { margin-top: 0 }
.card p { font-size: 9.6pt; margin: 0 }
.me { display: grid; grid-template-columns: 26mm 1fr; gap: 6mm; align-items: center; background: #eef2fd; border-radius: 4mm; padding: 5mm; margin: 3mm 0 5mm }
.avatar { width: 26mm; height: 26mm; border-radius: 50%; background: linear-gradient(135deg, #6c97ff, #b08cff); color: #fff; font-size: 26pt; font-weight: 700; display: grid; place-items: center }
.me p { margin: 0 0 1mm }
.chart { width: 100%; height: auto; margin: 2mm 0 1mm; font-family: 'Inter', sans-serif }
.chart .grid { stroke: #e7e4dc; stroke-width: 1 }
.chart .ax { font-size: 10px; fill: #77746c }
.chart .axl { font-size: 11px; fill: #55524b }
.chart .lab { font-size: 12px; font-weight: 700 }
.chart .lab2 { font-size: 11.5px; fill: #191816 }
.chart .legend { fill: #fff; stroke: #e1ded6 }
.chart .bt { font-size: 13px; font-weight: 600 }
.chart .bs { font-size: 10.5px; fill: #6a675f }
.cap { font-size: 8.8pt; color: #6a675f; margin: 0 0 3mm }
.tiles { display: grid; grid-template-columns: repeat(4, 1fr); gap: 3mm; margin: 4mm 0 }
.tile { background: #f4f2ec; border-radius: 3.5mm; padding: 3.5mm 4mm }
.tile b { display: block; font-size: 19pt; letter-spacing: -.02em }
.tile span { font-size: 8.8pt; color: #6a675f }
pre { background: #14171d; color: #e7e5de; border-radius: 3mm; padding: 3.5mm 4.5mm; font: 8.4pt/1.5 'DejaVu Sans Mono', monospace; margin: 2mm 0 3mm; white-space: pre-wrap }
pre .k { color: #7fa3ff }
code { font-family: 'DejaVu Sans Mono', monospace; font-size: 9pt; background: #f1efe9; padding: .3mm 1.3mm; border-radius: 1.2mm }
.two { display: grid; grid-template-columns: 1fr 1fr; gap: 5mm }
.callout { border-left: 1.2mm solid; border-radius: 1mm; padding: 3mm 4.5mm; margin: 3mm 0; font-size: 9.8pt; background: #f7f6f2 }
table { width: 100%; border-collapse: collapse; font-size: 9.4pt; margin: 2mm 0 3mm }
th, td { text-align: left; padding: 1.7mm 2.5mm; border-bottom: 1px solid #e7e4dc; vertical-align: top }
th { font-size: 8.4pt; color: #6a675f; text-transform: uppercase; letter-spacing: .05em }
.phase { margin: 0 0 4.5mm }
.phase .hd { display: flex; justify-content: space-between; align-items: baseline; font-weight: 600 }
.phase .hd small { color: #6a675f; font-weight: 400 }
.bar { height: 2.4mm; background: #e7e4dc; border-radius: 9px; margin: 1.5mm 0 2mm; overflow: hidden }
.bar i { display: block; height: 100%; border-radius: 9px }
.items { columns: 2; column-gap: 6mm; font-size: 9pt; margin: 0; padding: 0; list-style: none }
.items li { break-inside: avoid; margin: 0 0 1mm; padding-left: 5mm; position: relative }
.items li::before { content: ''; position: absolute; left: 0; top: 1.3mm; width: 2.8mm; height: 2.8mm; border-radius: .9mm; border: 1.2px solid #bbb7ac }
.items li.d { color: #6a675f }
.items li.d::before { background: #1f9d6b; border-color: #1f9d6b }
.commits td:first-child { font-family: 'DejaVu Sans Mono', monospace; font-size: 8.6pt; color: #3b6fe0; white-space: nowrap }
"""


def page(n, total, inner, cls=""):
    foot = f'<div class="foot"><span>Querylab · {esc(ABOUT["name"])}</span><span>{n} / {total}</span></div>' if cls != "cover" else ""
    return f'<section class="page {cls}">{inner}{foot}</section>'


def colorize_sql(s):
    s = esc(s)
    return re.sub(r"\b(SELECT|FROM|WHERE|JOIN|ON|AND|OR|ORDER BY|LIMIT)\b", r'<span class="k">\1</span>', s)


def build_html():
    stats, loc, commits, phases = load_data()
    bt, pl = stats["btree"], stats["planner"]
    total_loc = sum(loc.values())
    all_items = [i for p in phases for i in p["items"]]
    done = sum(1 for d, _ in all_items if d)
    today = datetime.date.today()
    meses = ["janeiro", "fevereiro", "março", "abril", "maio", "junho", "julho", "agosto", "setembro", "outubro", "novembro", "dezembro"]
    data_txt = f"{today.day} de {meses[today.month-1]} de {today.year}"
    last_bt = bt[-1]
    ex = next(c for c in pl if c["label"] == "JOIN de 1 utilizador")
    ex_age = next(c for c in pl if c["label"] == "Filtro por idade")
    ex_10 = next(c for c in pl if c["label"] == "Pedidos caros (10%)")
    ex_99 = next(c for c in pl if c["label"] == "Pedidos muito caros")
    TOTAL = 10
    P = []

    # 1. capa
    P.append(page(1, TOTAL, f"""
      <div class="top"><div class="mark"></div>
        <h1>Querylab</h1>
        <div class="sub">Ver uma base de dados por dentro: B-Tree, SQL e planos de execução, tudo animado.</div></div>
      <div class="bottom"><div class="chips"><span>Linguagem C</span><span>Bases de dados</span><span>B-Trees</span><span>Parser de SQL</span><span>Query planner</span><span>Visualização web</span></div>
        <div class="by">Feito por <b>{esc(ABOUT['name'])}</b> · {esc(ABOUT['line'])}<br>{data_txt}</div></div>""", "cover"))

    # 2. quem sou + resumo
    P.append(page(2, TOTAL, f"""
      <span class="tag" style="background:{BLUE}">Introdução</span>
      <h2>Olá, sou o {esc(ABOUT['name'])} 👋</h2>
      <div class="me"><div class="avatar">{esc(ABOUT['name'][0])}</div><div><p><b>{esc(ABOUT['name'])}</b> · {esc(ABOUT['line'])}</p><p>{esc(ABOUT['bio'])}</p></div></div>
      <h2>O Querylab numa página</h2>
      <p>O <b>Querylab</b> é uma suite visual que <b>abre a caixa negra de uma base de dados</b>. Escreves uma query ou guardas uns números e vês, passo a passo e com animações, o que o motor faz lá dentro. O motor está escrito de raiz em <b>C</b>; a parte visual corre no browser.</p>
      <div class="cards">
        <div class="card"><h3 style="color:{BLUE}">O que é</h3><p>Três ferramentas num só projeto: um <b>visualizador de B-Trees</b>, um <b>parser de SQL</b> e um <b>query planner</b> que mostra a árvore de execução de uma query com os custos.</p></div>
        <div class="card"><h3 style="color:{PURPLE}">Para que serve</h3><p>Para <b>perceber</b> coisas que no curso aparecem só em slides: porque é que um índice acelera uma query, como se divide um nó, porque é que às vezes o índice <i>não</i> ajuda.</p></div>
        <div class="card"><h3 style="color:{GREEN}">Porque o criei</h3><p>Muita gente diz que <b>projetos e experiência pesam mais do que notas</b> quando se procura estágio ou emprego. Quis um projeto grande, difícil e bonito de mostrar.</p></div>
      </div>
      <h3>A ideia, em duas frases</h3>
      <p>Em vez de usar SQL como uma caixa negra (escrevo a query, recebo o resultado), quis <b>construir as peças</b> que fazem isso acontecer e <b>vê-las a trabalhar</b>. Se consigo explicar uma coisa com uma animação, é porque a percebi mesmo.</p>
      <div class="tiles">
        <div class="tile"><b>{total_loc}</b><span>linhas de código</span></div>
        <div class="tile"><b>{len(commits)}</b><span>commits (e a contar)</span></div>
        <div class="tile"><b>{done}/{len(all_items)}</b><span>tarefas do roadmap</span></div>
        <div class="tile"><b>350 mil</b><span>queries de fuzzing sem crashes</span></div>
      </div>"""))

    # 3. arquitetura
    P.append(page(3, TOTAL, f"""
      <span class="tag" style="background:{PURPLE}">Visão geral</span>
      <h2>Como está montado</h2>
      <p>O coração é o <b>motor em C</b>. Ele não sabe nada de páginas web: recebe comandos em texto (<code>insert 5</code>, <code>plan SELECT ...</code>) e responde com JSON. Um servidor Node muito pequeno liga o browser a esse motor, e o browser desenha tudo.</p>
      {diagram_arch()}
      <p class="cap">Figura 1 · Arquitetura. Separar o motor da interface permite, mais tarde, trocar o servidor por WebAssembly sem mexer no C.</p>
      <h3>Porquê estas escolhas</h3>
      <table>
        <tr><th>Escolha</th><th>Porquê</th></tr>
        <tr><td><b>C</b> para o motor</td><td>É a linguagem das bases de dados reais (SQLite, PostgreSQL) e obriga-me a gerir memória e estruturas de dados à mão.</td></tr>
        <tr><td><b>Arena de memória</b></td><td>A árvore do SQL e os planos vivem numa arena: libertam-se de uma vez, sem <code>free</code> espalhados e sem fugas.</td></tr>
        <tr><td><b>JSON</b> entre motor e interface</td><td>Simples de ver, de testar e de reutilizar no futuro com WebAssembly.</td></tr>
        <tr><td><b>Sem frameworks</b> no frontend</td><td>JavaScript simples e SVG: poucas dependências, tudo percetível.</td></tr>
        <tr><td><b>Testes + sanitizers</b></td><td>Tudo o que escrevo em C corre com AddressSanitizer e UBSan ligados.</td></tr>
      </table>
      <div class="callout" style="border-color:{ORANGE}"><b>Nota honesta:</b> este PC não tinha compilador de WebAssembly, por isso comecei com o motor a correr como processo. A interface não muda quando se passar para WASM.</div>"""))

    # 4. fase 1 B-Tree
    P.append(page(4, TOTAL, f"""
      <span class="tag" style="background:{BLUE}">Fase 1</span>
      <h2>A B-Tree: como um índice encontra tudo tão depressa</h2>
      <p>Uma base de dados com milhões de linhas não pode ler tudo de cada vez que fazes uma pesquisa. Usa um <b>índice</b>, quase sempre uma <b>B-Tree</b>: uma árvore em que cada nó guarda várias chaves ordenadas. Para encontrar uma chave, desces um nó de cada vez, e <b>a altura da árvore cresce muito devagar</b>.</p>
      <h3>Como a árvore cresce: o split</h3>
      <p>Quando um nó fica com chaves a mais, <b>divide-se em dois</b> e a chave do meio sobe para o pai. É assim que a árvore se mantém equilibrada, com todas as folhas à mesma profundidade.</p>
      {diagram_split()}
      <p class="cap">Figura 2 · Um split. Cada nó guarda no máximo 3 chaves (de propósito pequeno, para se ver acontecer).</p>
      <h3>O resultado, com números reais do meu motor</h3>
      {chart_btree(bt)}
      <p class="cap">Figura 3 · Medido no motor em C, com chaves aleatórias. Escala logarítmica nos dois eixos.</p>
      <p>Com <b>{fmt_n(last_bt['n'])} chaves</b>, uma pesquisa passa por <b>{last_bt['height']} nós</b> em vez de ler em média <b>{fmt_n(last_bt['n']/2)}</b>. Nesta demo cada nó só tem 3 chaves; numa base de dados real cabem centenas, e a árvore fica ainda mais baixa.</p>
      <div class="callout" style="border-color:{BLUE}"><b>O que tem de especial:</b> também <b>remove</b> chaves (pede emprestado aos vizinhos ou junta nós). É a parte difícil, e os testes verificam passo a passo que todos os nós mantêm o mínimo de chaves e que as folhas ficam ao mesmo nível.</div>"""))

    # 5. fase 2 parser
    P.append(page(5, TOTAL, f"""
      <span class="tag" style="background:{ORANGE}">Fase 2</span>
      <h2>O parser: ensinar o C a ler SQL</h2>
      <p>Antes de executar uma query, o motor tem de <b>perceber o que lá está escrito</b>. Isso faz-se em dois passos: o <b>tokenizer</b> parte o texto em peças (palavras-chave, nomes, números) e o <b>parser</b> organiza essas peças numa árvore, a <b>AST</b>.</p>
      {diagram_parser()}
      <p class="cap">Figura 4 · Do texto à árvore, para uma query simples.</p>
      <h3>O que o meu parser já percebe</h3>
      <div class="two"><div>
      <pre>{colorize_sql(SAMPLE_SQL)}</pre></div><div>
      <p style="font-size:9.6pt"><b>SELECT</b> com <code>JOIN</code>, <code>WHERE</code>, <code>ORDER BY</code> e <code>LIMIT</code>; <b>INSERT</b> com várias linhas; <b>CREATE TABLE</b> com <code>PRIMARY KEY</code> e <code>NOT NULL</code>.</p>
      <p style="font-size:9.6pt">Respeita a <b>precedência</b>: <code>a OR b AND c</code> lê-se como <code>a OR (b AND c)</code>, e os parênteses mudam isso.</p></div></div>
      <h3>Erros que ajudam</h3>
      <pre>linha 1, coluna 1: esperava SELECT, INSERT ou CREATE mas encontrei 'SELEC'
linha 2, coluna 1: esperava o nome de uma tabela mas encontrei o fim da query
linha 1, coluna 31: texto sem fecho (falta a plica ')</pre>
      <div class="callout" style="border-color:{ORANGE}"><b>Robustez:</b> como o parser recebe texto escrito por pessoas, testei-o com <b>200 000 queries corrompidas ao acaso</b> (fuzzing), com sanitizers ligados. Zero crashes e zero erros de memória.</div>"""))

    # 6. planner
    P.append(page(6, TOTAL, f"""
      <span class="tag" style="background:{PINK}">Fase 2</span>
      <h2>O query planner: como o motor decide o caminho</h2>
      <p>A mesma query pode ser executada de muitas maneiras. O <b>planner</b> compara as opções, <b>estima o custo de cada uma</b> e escolhe a mais barata. O resultado é uma árvore de operadores: <code>Seq Scan</code>, <code>Index Scan</code>, <code>Filter</code>, <code>Hash Join</code>, <code>Nested Loop</code>, <code>Sort</code>...</p>
      <h3>O que ele tem de decidir</h3>
      <table>
        <tr><th>Decisão</th><th>Como escolhe</th></tr>
        <tr><td>Ler a tabela toda ou usar um índice?</td><td>Estima quantas linhas passam no filtro (seletividade) e compara os custos.</td></tr>
        <tr><td>Que algoritmo de JOIN?</td><td>Hash Join, ou Nested Loop com pesquisas no índice da outra tabela.</td></tr>
        <tr><td>Que tabela entra primeiro?</td><td>Experimenta <b>todas as ordens</b> (até 5 tabelas) e fica com a mais barata.</td></tr>
      </table>
      <h3>O efeito dos índices, em custos reais</h3>
      {chart_planner(pl)}
      <p class="cap">Figura 5 · Custo estimado de cada plano, no modelo do Querylab (unidade: ler uma página sequencial).</p>
      <p>Repara nas duas últimas linhas: <b>o índice existe mas o planner não o usa</b>, porque fazer as contas diz-lhe que não compensa. Quem decide é o custo, não a existência do índice.</p>
      <div class="callout" style="border-color:{PINK}"><b>Em resumo:</b> na query do filtro por idade o custo desce de {ex_age['cost_plain']:.0f} para {ex_age['cost_idx']:.1f}; no JOIN de um só utilizador desce de {ex['cost_plain']:.0f} para {ex['cost_idx']:.0f}.</div>"""))

    # 6b. ler um plano
    P.append(page(7, TOTAL, f"""
      <span class="tag" style="background:{PINK}">Fase 2</span>
      <h2>Ler um plano, e a lição dos índices</h2>
      <p>Um plano lê-se de baixo para cima: as folhas leem dados, os nós de cima combinam-nos. Cada linha mostra o <b>custo acumulado</b> e as <b>linhas estimadas</b>. Esta é a mesma query, <code>{esc(ex['sql'][14:])}</code>, planeada de duas maneiras:</p>
      <h3>Sem índices · custo {ex['cost_plain']:.0f}</h3>
      <pre>{esc(ex['plan_plain'].strip())}</pre>
      <h3>Com índice em <code>{esc(ex['index'])}</code> · custo {ex['cost_idx']:.0f}</h3>
      <pre>{esc(ex['plan_idx'].strip())}</pre>
      <p>Sem índice, o motor lê as 50 000 encomendas todas à procura das do utilizador 5. Com índice, <b>vai direto ao utilizador e pesquisa só as encomendas dele</b>: {ex['cost_plain']/ex['cost_idx']:.0f} vezes mais barato.</p>
      <div class="callout" style="border-color:{PINK}"><b>A parte de que mais gosto:</b> um índice <b>nem sempre ganha</b>. Em <i>«pedidos caros (10%)»</i> o índice existe mas o planner ignora-o ({ex_10['cost_idx']:.0f} contra {ex_10['cost_plain']:.0f}), porque ler 5 000 linhas uma a uma custa mais do que varrer a tabela. Em <i>«muito caros»</i> (1%) já compensa: {ex_99['cost_plain']:.0f} → {ex_99['cost_idx']:.0f}. É assim que as bases de dados a sério se comportam.</div>
      <h3>O modelo de custos</h3>
      <table>
        <tr><th>Operação</th><th>Custo</th></tr>
        <tr><td>Ler uma página (100 linhas) em sequência</td><td>1</td></tr>
        <tr><td>Avaliar um filtro numa linha</td><td>0.01</td></tr>
        <tr><td>Descer a B-Tree + ler cada linha pelo índice</td><td>3 + 0.5 por linha</td></tr>
        <tr><td>Pesquisa no índice dentro de um Nested Loop</td><td>1.5 por pesquisa</td></tr>
        <tr><td>Hash Join: construir e consultar a hash table</td><td>0.02 por linha</td></tr>
        <tr><td>Ordenar n linhas</td><td>n · log₂(n) · 0.001</td></tr>
      </table>
      <p class="cap">Valores simplificados de propósito, para os resultados serem fáceis de explicar. Um motor real calibra estes números com medições. O planner assume ainda que as colunas são independentes e só planeia <code>SELECT</code>.</p>"""))

    # 7. qualidade
    P.append(page(8, TOTAL, f"""
      <span class="tag" style="background:{GREEN}">Qualidade</span>
      <h2>Como sei que funciona</h2>
      <p>Escrever C sem rede de segurança é fácil de estragar, por isso testei tudo e de várias maneiras.</p>
      <div class="cards">
        <div class="card"><h3 style="color:{GREEN}">Testes</h3><p>Cada módulo tem os seus: B-Tree (1000 e 2000 chaves), parser (casos válidos, precedência e 17 erros) e planner (seletividade, índices, joins e erros). Correm com <code>make test</code>.</p></div>
        <div class="card"><h3 style="color:{BLUE}">Sanitizers</h3><p>Todos os testes correm com <b>AddressSanitizer</b> e <b>UBSan</b>, que apanham fugas de memória, acessos fora dos limites e comportamento indefinido.</p></div>
        <div class="card"><h3 style="color:{ORANGE}">Fuzzing</h3><p><b>200 mil</b> queries corrompidas no parser e <b>150 mil</b> no planner. Sem crashes, e os custos calculados são sempre válidos.</p></div>
      </div>
      <h3>Uma história de bug</h3>
      <p>Ao testar o planner, uma asserção falhou: a condição <code>o.total &gt; 500</code> aparecia <b>duas vezes</b> no plano. O filtro local de uma tabela estava a ser aplicado outra vez quando ela entrava num JOIN, o que fazia o planner <b>subestimar as linhas</b>. Foi um teste que o apanhou, e agora esse caso está lá para sempre, para não voltar.</p>
      <h3>Quanto código, e de quê</h3>
      {chart_loc(loc)}
      <p class="cap">Figura 7 · Linhas por área. Há quase tanto código de testes como de motor, de propósito.</p>
      <h3>Histórico</h3>
      <table class="commits">{''.join(f'<tr><td>{h}</td><td>{esc(s)}</td><td style="white-space:nowrap;color:#6a675f">{d}</td></tr>' for h, s, d in commits)}</table>"""))

    # 8. roadmap
    blocks = []
    for i, p in enumerate(phases):
        d = sum(1 for x, _ in p["items"] if x)
        w = round(100 * d / len(p["items"]))
        col = PHASE_COLORS[i % 5]
        lis = "".join(f'<li class="{"d" if x else ""}">{esc(re.sub(chr(96), "", t))}</li>' for x, t in p["items"])
        blocks.append(f'<div class="phase"><div class="hd"><span style="color:{col}">Fase {i+1} · {esc(p["title"])}</span><small>{d}/{len(p["items"])} · {w}%</small></div>'
                      f'<div class="bar"><i style="width:{w}%;background:{col}"></i></div><ul class="items">{lis}</ul></div>')
    P.append(page(9, TOTAL, f"""
      <span class="tag" style="background:{PURPLE}">Roadmap</span>
      <h2>Onde estou e o que falta</h2>
      <p>O plano está dividido em 5 fases. A dashboard do projeto (<code>/dashboard.html</code>) lê este mesmo roadmap e mostra o progresso em tempo real. Neste momento: <b>{done} de {len(all_items)} tarefas</b> feitas ({round(100*done/len(all_items))}%).</p>
      {''.join(blocks)}
      <div class="callout" style="border-color:{PURPLE}"><b>Sobre a Fase 3:</b> já fiz um <b>protótipo interativo</b> do editor de diagramas ER (arrastar tabelas, ligar chaves estrangeiras, gerar SQL para PostgreSQL, MySQL e SQLite, com avisos de schema). Falta passá-lo para o projeto a sério e ligá-lo ao parser em C.</div>"""))

    # 9. aprendi
    P.append(page(10, TOTAL, f"""
      <span class="tag" style="background:{GREEN}">Fecho</span>
      <h2>O que aprendi e para onde vou</h2>
      <div class="two"><div>
      <h3>O que aprendi até agora</h3>
      <p>• Como uma <b>B-Tree</b> se mantém equilibrada, e que a remoção é bem mais difícil do que a inserção.<br>
      • Como se escreve um <b>parser recursivo</b> e como dar <b>erros úteis</b>.<br>
      • Que um <b>modelo de custos</b> é só aritmética bem pensada, mas explica decisões que pareciam mágicas.<br>
      • Que <b>testes + sanitizers + fuzzing</b> apanham bugs que eu nunca ia ver à mão.<br>
      • Que um bom <b>commit</b> explica o porquê, não só o quê.</p></div><div>
      <h3>Próximos passos</h3>
      <p>1. A <b>página visual do planner</b>: escreves SQL e vês a árvore com custos.<br>
      2. Compilar o motor para <b>WebAssembly</b> e correr tudo no browser.<br>
      3. Levar o <b>editor ER</b> para o projeto e gerar migrações (<code>ALTER TABLE</code>).<br>
      4. <b>GIFs no README</b> e demo online.<br>
      5. Suportar mais SQL: <code>GROUP BY</code>, <code>LEFT JOIN</code>, <code>LIKE</code>.</p></div></div>
      <h3>Como experimentar</h3>
      <pre><span class="k">git</span> clone &lt;repositório&gt; &amp;&amp; cd Querylab
<span class="k">make</span> test      <span style="color:#8b8880"># corre todos os testes (precisa de gcc)</span>
<span class="k">make</span> run       <span style="color:#8b8880"># abre http://localhost:5173 (precisa de node)</span>
<span class="k">make</span> pdf       <span style="color:#8b8880"># regenera este PDF com os números atuais</span></pre>
      <div class="callout" style="border-color:{GREEN}"><b>Este PDF também é gerado por código.</b> Os gráficos usam os números reais do motor em C (altura da B-Tree, custos do planner), o git e o roadmap. Quando o projeto crescer, basta correr <code>make pdf</code>.</div>
      <p style="margin-top:8mm;font-size:12pt"><b>Obrigado por ler!</b> Se tiveres feedback ou ideias, adoro ouvir. — {esc(ABOUT['name'])}</p>"""))

    return f"<!doctype html><html lang='pt'><head><meta charset='utf-8'><title>Querylab</title><style>{CSS}</style></head><body>{''.join(P)}</body></html>"


def find_chrome():
    for c in ("google-chrome", "google-chrome-stable", "chromium", "chromium-browser"):
        p = shutil.which(c)
        if p:
            return p
    sys.exit("Nao encontrei o Chrome/Chromium para gerar o PDF.")


def main():
    os.makedirs(os.path.dirname(OUT_HTML), exist_ok=True)
    with open(OUT_HTML, "w", encoding="utf-8") as f:
        f.write(build_html())
    subprocess.run([find_chrome(), "--headless=new", "--no-sandbox", "--disable-gpu", "--no-pdf-header-footer",
                    f"--print-to-pdf={OUT_PDF}", "file://" + OUT_HTML], check=True, capture_output=True)
    print("PDF criado em", os.path.relpath(OUT_PDF, ROOT))


if __name__ == "__main__":
    main()
