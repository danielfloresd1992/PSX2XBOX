"""Genera las imágenes SVG del README (docs/img/) con el estilo de la aplicación:
negro y verde neón del Xbox clásico, los colores de los botones de la PS1 y la
fuente Orbitron de la app, convertida a trazos para que se vea igual en
cualquier navegador (GitHub no carga fuentes dentro de las imágenes).

Uso:
    python -m pip install fonttools
    python docs/generar_imagenes.py
"""
from __future__ import annotations
import html
import os
import re

from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.transformPen import TransformPen
from fontTools.ttLib import TTFont
from fontTools.varLib import instancer

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "docs", "img")
FONT = os.path.join(ROOT, "psx2xbox", "assets", "Orbitron.ttf")
LOGO = os.path.join(ROOT, "psx2xbox", "assets", "logo.svg")

# colores de psx2xbox/gui/theme.py
GREEN, GREEN2, GREEN_DARK = "#7dff3a", "#9dff4a", "#2f9e12"
GREY, TITLE_GREY = "#c9ccd3", "#d7d9de"
PS_GREEN, PS_RED, PS_BLUE, PS_PINK = "#3ddc97", "#ff4d5e", "#5b8cff", "#ff7ad9"
YELLOW = "#ffd23f"
BG, PANEL, PANEL2, BORDER = "#0a0d0b", "#121814", "#18201a", "#24402a"
TEXT, MUTED = "#e3e6ea", "#8d96a0"
SANS = "'Segoe UI','Noto Sans','DejaVu Sans',Helvetica,Arial,sans-serif"
MONO = "Consolas,'SF Mono',Menlo,'DejaVu Sans Mono',monospace"
W = 1280                       # ancho de todas las imágenes (se escalan al 100 %)

# los cuatro símbolos de la consola, con su color
SYMBOLS = [("tri", PS_GREEN), ("circ", PS_RED), ("cross", PS_BLUE), ("sq", PS_PINK)]


def num(v: float) -> str:
    s = f"{v:.1f}"
    return s[:-2] if s.endswith(".0") else s


class Orbitron:
    """La fuente de la app a un peso fijo; convierte texto en trazos SVG."""

    def __init__(self, weight: int):
        f = instancer.instantiateVariableFont(TTFont(FONT), {"wght": weight})
        self.gs, self.cmap, self.hmtx = f.getGlyphSet(), f.getBestCmap(), f["hmtx"]
        self.upm = f["head"].unitsPerEm

    def _g(self, ch: str) -> str:
        return self.cmap.get(ord(ch)) or self.cmap[ord(" ")]

    def width(self, text: str, size: float, spacing: float = 0) -> float:
        return sum(self.hmtx[self._g(c)][0] for c in text) * size / self.upm + spacing * max(0, len(text) - 1)

    def d(self, text: str, size: float, x: float, y: float, spacing: float = 0, anchor: str = "start") -> str:
        w = self.width(text, size, spacing)
        x -= {"start": 0, "middle": w / 2, "end": w}[anchor]
        s = size / self.upm
        pen = SVGPathPen(self.gs, ntos=num)
        for c in text:
            g = self._g(c)
            self.gs[g].draw(TransformPen(pen, (s, 0, 0, -s, x, y)))
            x += self.hmtx[g][0] * s + spacing
        return pen.getCommands()

    def text(self, text, size, x, y, fill, spacing=0, anchor="start", extra=""):
        return f'<path d="{self.d(text, size, x, y, spacing, anchor)}" fill="{fill}" {extra}/>'

    def parts(self, parts, size, x, y, spacing=0, anchor="start", extra=""):
        """Varias palabras seguidas, cada una con su color (p. ej. PSX/2/XBOX)."""
        full = "".join(t for t, _ in parts)
        w = self.width(full, size, spacing)
        x -= {"start": 0, "middle": w / 2, "end": w}[anchor]
        out = []
        for t, col in parts:
            out.append(self.text(t, size, x, y, col, spacing, extra=extra))
            x += self.width(t, size, spacing) + spacing
        return "\n".join(out)


F900, F700, F500 = Orbitron(900), Orbitron(700), Orbitron(500)
TITLE_PARTS = [("PSX", TITLE_GREY), ("2", PS_RED), ("XBOX", GREEN)]


def sans(text, size, x, y, fill=GREY, anchor="start", weight=400, extra=""):
    return (f'<text x="{num(x)}" y="{num(y)}" font-family="{SANS}" font-size="{size}" font-weight="{weight}" '
            f'fill="{fill}" text-anchor="{anchor}" {extra}>{html.escape(text)}</text>')


def mono(text, size, x, y, fill=GREEN, anchor="start", extra=""):
    return (f'<text x="{num(x)}" y="{num(y)}" font-family="{MONO}" font-size="{size}" fill="{fill}" '
            f'text-anchor="{anchor}" {extra}>{html.escape(text)}</text>')


def symbol(kind, cx, cy, r, color, sw=4, extra=""):
    a = f'fill="none" stroke="{color}" stroke-width="{sw}" stroke-linecap="round" stroke-linejoin="round" {extra}'
    if kind == "tri":
        return (f'<polygon points="{num(cx)},{num(cy - r)} {num(cx + r * .95)},{num(cy + r * .65)} '
                f'{num(cx - r * .95)},{num(cy + r * .65)}" {a}/>')
    if kind == "circ":
        return f'<circle cx="{num(cx)}" cy="{num(cy)}" r="{num(r * .85)}" {a}/>'
    if kind == "cross":
        k = r * .72
        return (f'<path d="M{num(cx - k)} {num(cy - k)}L{num(cx + k)} {num(cy + k)}M{num(cx + k)} {num(cy - k)}'
                f'L{num(cx - k)} {num(cy + k)}" {a}/>')
    k = r * .74
    return f'<rect x="{num(cx - k)}" y="{num(cy - k)}" width="{num(2 * k)}" height="{num(2 * k)}" rx="2" {a}/>'


def logo(x, y, size, prefix):
    """El logo de la app (logo.svg) incrustado, con su texto convertido a trazos."""
    src = open(LOGO, encoding="utf-8").read()
    inner = src[src.index(">", src.index("<svg")) + 1:src.rindex("</svg>")]
    inner = re.sub(r"<!--.*?-->", "", inner, flags=re.S)
    for i in re.findall(r'id="([^"]+)"', inner):
        inner = inner.replace(f'id="{i}"', f'id="{prefix}-{i}"').replace(f"url(#{i})", f"url(#{prefix}-{i})")
    t = re.search(r"<text.*?</text>", inner, re.S).group(0)
    inner = inner.replace(t, F900.parts(TITLE_PARTS, 50, 256, 452, spacing=3, anchor="middle"))
    inner = re.sub(r"\n\s*\n", "\n", inner)
    return f'<svg x="{num(x)}" y="{num(y)}" width="{num(size)}" height="{num(size)}" viewBox="0 0 512 512">{inner}</svg>'


def hexcore(cx, cy, r, gid):
    """El núcleo verde con chevron del logo."""
    pts = " ".join(f"{num(cx + r * dx)},{num(cy + r * dy)}"
                   for dx, dy in ((0, -1), (.866, -.5), (.866, .5), (0, 1), (-.866, .5), (-.866, -.5)))
    k = r * .36
    return (f'<polygon points="{pts}" fill="url(#{gid})" filter="url(#glow)"/>'
            f'<polygon points="{pts}" fill="none" stroke="#eaffc7" stroke-opacity=".85" stroke-width="{num(r * .07)}"/>'
            f'<path d="M{num(cx - k * .7)} {num(cy - k * 1.2)}L{num(cx + k * .75)} {num(cy)}L{num(cx - k * .7)} {num(cy + k * 1.2)}" '
            f'fill="none" stroke="#0b1a08" stroke-width="{num(r * .3)}" stroke-linecap="round" stroke-linejoin="round"/>')


COMMON_DEFS = f"""
<radialGradient id="bgr" cx=".85" cy="0" r="1.25">
  <stop offset="0" stop-color="#16361d"/><stop offset=".5" stop-color="{BG}"/><stop offset="1" stop-color="#060807"/>
</radialGradient>
<radialGradient id="core" cx=".5" cy=".45" r=".6">
  <stop offset="0" stop-color="#e9ffb8"/><stop offset=".35" stop-color="#9dff2e"/>
  <stop offset=".8" stop-color="#36c20f"/><stop offset="1" stop-color="#1c7a06"/>
</radialGradient>
<linearGradient id="panel" x1="0" y1="0" x2="1" y2="1">
  <stop offset="0" stop-color="#16231a"/><stop offset="1" stop-color="#0d120f"/>
</linearGradient>
<pattern id="grid" width="40" height="40" patternUnits="userSpaceOnUse">
  <path d="M40 0H0V40" fill="none" stroke="{GREEN}" stroke-opacity=".05"/>
</pattern>
<pattern id="scan" width="6" height="6" patternUnits="userSpaceOnUse">
  <path d="M0 1H6" stroke="{GREEN}" stroke-opacity=".035"/>
</pattern>
<filter id="glow" x="-50%" y="-50%" width="200%" height="200%">
  <feGaussianBlur stdDeviation="6" result="b"/>
  <feMerge><feMergeNode in="b"/><feMergeNode in="SourceGraphic"/></feMerge>
</filter>
<filter id="blur" x="-30%" y="-80%" width="160%" height="260%"><feGaussianBlur stdDeviation="10"/></filter>
<marker id="arrow" viewBox="0 0 10 10" refX="8" refY="5" markerWidth="7" markerHeight="7" orient="auto-start-reverse">
  <path d="M0 0L10 5L0 10z" fill="{GREEN}"/>
</marker>
"""

COMMON_CSS = """
@keyframes pulse { 0%,100% { opacity: .35 } 50% { opacity: .95 } }
@keyframes float { 0%,100% { transform: translateY(0) } 50% { transform: translateY(-12px) } }
@keyframes sweep { from { transform: translateX(-600px) skewX(-20deg) } to { transform: translateX(1900px) skewX(-20deg) } }
@keyframes dash { to { stroke-dashoffset: -32 } }
@keyframes blink { 0%,100% { opacity: 1 } 50% { opacity: .35 } }
.pulse { animation: pulse 3.2s ease-in-out infinite }
.float { animation: float 6s ease-in-out infinite }
.d1 { animation-delay: -1.5s } .d2 { animation-delay: -3s } .d3 { animation-delay: -4.5s }
.sweep { animation: sweep 9s linear infinite }
.flow { stroke-dasharray: 10 6; animation: dash 1.1s linear infinite }
.blink { animation: blink 2.4s ease-in-out infinite }
@media (prefers-reduced-motion: reduce) { * { animation: none !important } }
"""


def document(w, h, body, title, defs="", css=""):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}" '
            f'role="img" aria-label="{html.escape(title)}">\n<title>{html.escape(title)}</title>\n'
            f"<defs>{COMMON_DEFS}{defs}</defs>\n<style>{COMMON_CSS}{css}</style>\n{body}\n</svg>\n")


def card(w, h, cid, fill="url(#bgr)", texture=True):
    """Fondo de tarjeta como el de la app: degradado, rejilla, líneas de escaneo y borde verde."""
    out = [f'<clipPath id="{cid}"><rect x="2" y="2" width="{w - 4}" height="{h - 4}" rx="26"/></clipPath>',
           f'<rect x="2" y="2" width="{w - 4}" height="{h - 4}" rx="26" fill="{fill}"/>']
    if texture:
        out.append(f'<g clip-path="url(#{cid})"><rect width="{w}" height="{h}" fill="url(#grid)"/>'
                   f'<rect width="{w}" height="{h}" fill="url(#scan)"/></g>')
    out.append(f'<rect x="2" y="2" width="{w - 4}" height="{h - 4}" rx="26" fill="none" stroke="{GREEN}" '
               f'stroke-opacity=".45" stroke-width="2.5"/>')
    return "\n".join(out)


def sweep(w, h, cid):
    return (f'<g clip-path="url(#{cid})"><rect class="sweep" x="0" y="-40" width="260" height="{h + 80}" '
            f'fill="url(#sweepg)"/></g>')


SWEEP_DEF = """<linearGradient id="sweepg" x1="0" x2="1">
  <stop offset="0" stop-color="#fff" stop-opacity="0"/><stop offset=".5" stop-color="#cfffb0" stop-opacity=".07"/>
  <stop offset="1" stop-color="#fff" stop-opacity="0"/></linearGradient>"""


def dots(x, y, r=7, gap=22):
    return "".join(f'<circle cx="{x + i * gap}" cy="{y}" r="{r}" fill="{c}"/>' for i, (_, c) in enumerate(SYMBOLS))


# ---------------------------------------------------------------- portada
def banner():
    H = 470
    b = [card(W, H, "bc"), sweep(W, H, "bc")]
    # símbolos flotando al fondo, en rombo como los botones del mando
    cx, cy, k = 1162, 330, 60
    for i, (kind, col, x, y) in enumerate([("tri", PS_GREEN, cx, cy - k), ("circ", PS_RED, cx + k, cy),
                                           ("cross", PS_BLUE, cx, cy + k), ("sq", PS_PINK, cx - k, cy)]):
        b.append(f'<g class="float d{i}" opacity=".28">{symbol(kind, x, y, 22, col, 5)}</g>')
    b.append(logo(64, 70, 330, "lg"))
    # título con brillo verde
    size = 104
    x0 = 440
    b.append(f'<g class="pulse" filter="url(#blur)" opacity=".8">'
             f'{F900.parts([(t, GREEN if c == GREEN else "none") for t, c in TITLE_PARTS], size, x0, 196, 4)}</g>')
    b.append(F900.parts(TITLE_PARTS, size, x0, 196, 4))
    b.append(F700.text("RECOMPILADOR ESTÁTICO", 23, x0 + 4, 244, GREEN2, spacing=6))
    b.append(f'<rect x="{x0 + 4}" y="258" width="{num(F700.width("RECOMPILADOR ESTÁTICO", 23, 6))}" height="3" rx="1.5" '
             f'fill="url(#uline)"/>')
    b.append(sans("Traduce el código MIPS de tus juegos de PlayStation a C nativo", 21, x0 + 4, 300, GREY))
    b.append(sans("y lo compila para el Pentium III del Xbox original.", 21, x0 + 4, 330, GREY))
    # chips
    x = x0 + 4
    for i, label in enumerate(["MIPS R3000A", "C NATIVO", "GPU NV2A", "XBE + ISO"]):
        col = SYMBOLS[i][1]
        tw = F700.width(label, 13, 1.5)
        b.append(f'<rect x="{num(x)}" y="368" width="{num(tw + 46)}" height="36" rx="18" fill="{col}" fill-opacity=".08" '
                 f'stroke="{col}" stroke-opacity=".75" stroke-width="1.5"/>')
        b.append(f'<circle cx="{num(x + 18)}" cy="386" r="5" fill="{col}"/>')
        b.append(F700.text(label, 13, x + 32, 391, TEXT, 1.5))
        x += tw + 58
    b.append(dots(1146, 52))
    b.append(F700.text("V0.1.0", 14, 1232, 446, GREEN, 2, "end", 'opacity=".8"'))
    b.append(F500.text("DESARROLLADO POR RATERITO66", 12, 440 + 4, 446, MUTED, 2.2))
    defs = SWEEP_DEF + f"""<linearGradient id="uline" x1="0" x2="1">
      <stop offset="0" stop-color="{GREEN}"/><stop offset="1" stop-color="{GREEN}" stop-opacity="0"/></linearGradient>"""
    return document(W, H, "\n".join(b), "PSX2XBOX: recompilador estático de PlayStation a Xbox original", defs)


# ---------------------------------------------------------------- cabeceras de sección
SECTIONS = [
    ("que-es", "QUÉ ES PSX2XBOX", "No es un emulador: es una traducción del juego a código nativo del Xbox"),
    ("caracteristicas", "CARACTERÍSTICAS", "Todo lo que hace, de un vistazo"),
    ("capturas", "LA APLICACIÓN", "Capturas reales de la interfaz, con un juego cargado"),
    ("como-funciona", "CÓMO FUNCIONA", "Del disco de PS1 al default.xbe en cinco pasos"),
    ("runtime", "EL RUNTIME", "La PlayStation reconstruida en C, pieza a pieza"),
    ("estado", "ESTADO DEL PROYECTO", "Qué funciona hoy y qué falta"),
    ("instalacion", "INSTALACIÓN", "Con el instalador de Windows o desde el código fuente"),
    ("uso", "USO", "De tu disco al Xbox en cinco pasos"),
    ("xbox", "EN EL XBOX", "Controles, controles.ini y memory cards"),
    ("desarrollo", "PARA DESARROLLADORES", "Estructura, pruebas y depuración en PC"),
    ("hoja-de-ruta", "HOJA DE RUTA", "Lo que viene después de la versión 0.1"),
    ("faq", "PREGUNTAS FRECUENTES", "Las dudas más habituales"),
    ("legal", "LEGAL Y LICENCIA", "Úsalo solo con tus propias copias"),
]


def section(i, slug, title, sub):
    H = 118
    kind, col = SYMBOLS[i % 4]
    b = [card(W, H, "sc", fill="url(#panel)", texture=True)]
    b.append(F900.text(f"{i + 1:02d}", 92, W - 34, 98, col, 4, "end", 'opacity=".13"'))
    b.append(f'<rect x="22" y="20" width="78" height="78" rx="18" fill="{col}" fill-opacity=".07" stroke="{col}" '
             f'stroke-opacity=".8" stroke-width="2"/>')
    b.append(f'<g class="pulse" filter="url(#glow)">{symbol(kind, 61, 61, 21, col, 5)}</g>')
    b.append(symbol(kind, 61, 61, 21, col, 5))
    b.append(F900.text(title, 38, 126, 64, TEXT, 2.5))
    b.append(sans(sub, 19, 128, 95, MUTED))
    tw = F900.width(title, 38, 2.5)
    b.append(f'<rect x="{num(126 + tw + 24)}" y="47" width="{num(max(0, W - 230 - (126 + tw + 24)))}" height="2" '
             f'rx="1" fill="url(#sl)"/>')
    defs = f"""<linearGradient id="sl" x1="0" x2="1"><stop offset="0" stop-color="{col}" stop-opacity=".7"/>
      <stop offset="1" stop-color="{col}" stop-opacity="0"/></linearGradient>"""
    return document(W, H, "\n".join(b), f"{i + 1:02d} · {title.capitalize()}", defs)


# ---------------------------------------------------------------- botones de navegación
NAV = [("que-es", "QUÉ ES"), ("caracteristicas", "FUNCIONES"), ("capturas", "CAPTURAS"),
       ("como-funciona", "CÓMO FUNCIONA"), ("instalacion", "INSTALAR"), ("uso", "USO"),
       ("xbox", "EN EL XBOX"), ("desarrollo", "DESARROLLO")]


def nav_button(i, label):
    kind, col = SYMBOLS[i % 4]
    tw = F700.width(label, 15, 2)
    w, h = int(tw + 78), 52
    b = [f'<rect x="1.5" y="1.5" width="{w - 3}" height="{h - 3}" rx="25" fill="{PANEL}" stroke="{col}" '
         f'stroke-opacity=".8" stroke-width="2"/>',
         symbol(kind, 30, h / 2, 9, col, 3),
         F700.text(label, 15, 50, h / 2 + 6, TEXT, 2)]
    return document(w, h, "\n".join(b), label.capitalize())


# ---------------------------------------------------------------- el flujo completo
def pipeline():
    H = 430
    b = [card(W, H, "pc")]
    steps = [
        ("DISCO PS1", ".cue .iso .chd", ".pbp .ecm .zip…", "disc"),
        ("LECTURA", "ISO 9660", "SYSTEM.CNF e ID", "doc"),
        ("ANÁLISIS", "funciones, saltos", "y tablas de saltos", "lens"),
        ("CÓDIGO C", "una función C", "por función MIPS", "code"),
        ("COMPILACIÓN", "clang + lld-link", "nxdk · Pentium III", "chip"),
        ("XBE / ISO", "cxbe y", "extract-xiso", "core"),
    ]
    cw, top, ch = 176, 44, 214
    gap = (W - 60 - 6 * cw) / 5
    xs = [30 + i * (cw + gap) for i in range(6)]
    for i, (title, l1, l2, icon) in enumerate(steps):
        x = xs[i]
        col = SYMBOLS[i % 4][1] if icon != "core" else GREEN
        cx = x + cw / 2
        b.append(f'<rect x="{num(x)}" y="{top}" width="{cw}" height="{ch}" rx="18" fill="url(#panel)" stroke="{col}" '
                 f'stroke-opacity=".7" stroke-width="2"/>')
        b.append(f'<circle cx="{num(x + 22)}" cy="{top + 22}" r="13" fill="{col}"/>')
        b.append(F900.text(str(i + 1), 14, x + 22, top + 27.5, BG, anchor="middle"))
        b.append(draw_icon(icon, cx, top + 82, col))
        b.append(F700.text(title, 15.5, cx, top + 152, TEXT, 1.2, "middle"))
        b.append(sans(l1, 15, cx, top + 178, MUTED, "middle"))
        b.append(sans(l2, 15, cx, top + 198, MUTED, "middle"))
        if i < 5:
            b.append(f'<line class="flow" x1="{num(x + cw + 4)}" y1="{top + 82}" x2="{num(xs[i + 1] - 6)}" '
                     f'y2="{top + 82}" stroke="{GREEN}" stroke-width="3" marker-end="url(#arrow)"/>')
    # runtime (debajo de "código C" y "compilación") y Xbox (debajo de XBE/ISO)
    ry, rh = 320, 84
    rx0, rx1 = xs[3], xs[4] + cw
    b.append(f'<rect x="{num(rx0)}" y="{ry}" width="{num(rx1 - rx0)}" height="{rh}" rx="18" fill="url(#panel)" '
             f'stroke="{GREEN}" stroke-opacity=".5" stroke-width="2" stroke-dasharray="6 5"/>')
    b.append(draw_icon("layers", rx0 + 40, ry + rh / 2, GREEN))
    b.append(F700.text("RUNTIME EN C", 15.5, rx0 + 74, ry + 36, TEXT, 1.2))
    b.append(sans("CPU · GTE · GPU · CD-ROM · MDEC · SIO · BIOS", 14, rx0 + 74, ry + 60, MUTED))
    cx5 = xs[4] + cw / 2
    b.append(f'<line class="flow" x1="{num(cx5)}" y1="{ry - 4}" x2="{num(cx5)}" y2="{top + ch + 8}" '
             f'stroke="{GREEN}" stroke-width="3" marker-end="url(#arrow)"/>')
    x6 = xs[5]
    b.append(f'<rect x="{num(x6)}" y="{ry}" width="{cw}" height="{rh}" rx="18" fill="{GREEN}" fill-opacity=".1" '
             f'stroke="{GREEN}" stroke-width="2.5"/>')
    b.append(draw_icon("xbox", x6 + 34, ry + rh / 2, GREEN))
    b.append(F900.text("XBOX", 19, x6 + 66, ry + 40, GREEN, 2))
    b.append(sans("E:\\Games\\ · xemu", 13, x6 + 66, ry + 62, GREY))
    cx6 = x6 + cw / 2
    b.append(f'<line class="flow" x1="{num(cx6)}" y1="{top + ch + 4}" x2="{num(cx6)}" y2="{ry - 8}" '
             f'stroke="{GREEN}" stroke-width="3" marker-end="url(#arrow)"/>')
    # leyenda a la izquierda, abajo
    b.append(F700.text("EN TU PC", 13, 34, ry + 30, GREEN, 3))
    b.append(sans("Todo el trabajo pesado se hace una sola vez,", 16, 34, ry + 56, GREY))
    b.append(sans("antes de copiar el juego a la consola.", 16, 34, ry + 78, GREY))
    return document(W, H, "\n".join(b), "Flujo de PSX2XBOX: disco, lectura, análisis, código C, compilación, XBE/ISO y Xbox",
                    DISC_DEFS)


DISC_DEFS = """<linearGradient id="discg" x1="0" y1="0" x2="1" y2="1">
  <stop offset="0" stop-color="#e9e9ec"/><stop offset=".45" stop-color="#b9bcc4"/><stop offset="1" stop-color="#7d818c"/></linearGradient>
<linearGradient id="rainbow" x1="0" y1="0" x2="1" y2="1">
  <stop offset="0" stop-color="#ff5e8a" stop-opacity=".75"/><stop offset=".3" stop-color="#ffd23f" stop-opacity=".55"/>
  <stop offset=".55" stop-color="#3ee07a" stop-opacity=".55"/><stop offset=".8" stop-color="#4aa3ff" stop-opacity=".7"/>
  <stop offset="1" stop-color="#b06bff" stop-opacity=".6"/></linearGradient>"""


def draw_icon(kind, cx, cy, col):
    s = f'fill="none" stroke="{col}" stroke-width="3" stroke-linecap="round" stroke-linejoin="round"'
    if kind == "disc":
        return (f'<circle cx="{num(cx)}" cy="{num(cy)}" r="36" fill="url(#discg)"/>'
                f'<circle cx="{num(cx)}" cy="{num(cy)}" r="36" fill="url(#rainbow)" opacity=".55"/>'
                f'<circle cx="{num(cx)}" cy="{num(cy)}" r="27" fill="none" stroke="#fff" stroke-opacity=".3" stroke-width="2"/>'
                f'<circle cx="{num(cx)}" cy="{num(cy)}" r="12" fill="#3c4048"/>'
                f'<circle cx="{num(cx)}" cy="{num(cy)}" r="6" fill="{BG}"/>')
    if kind == "doc":
        x, y = cx - 24, cy - 32
        lines = "".join(f'<path d="M{num(x + 10)} {num(y + 22 + k * 10)}H{num(x + 38 - (8 if k == 3 else 0))}" {s}/>'
                        for k in range(4))
        return (f'<path d="M{num(x)} {num(y)}H{num(x + 34)}L{num(x + 48)} {num(y + 14)}V{num(y + 64)}H{num(x)}Z" {s}/>'
                f'<path d="M{num(x + 34)} {num(y)}V{num(y + 14)}H{num(x + 48)}" {s}/>{lines}')
    if kind == "lens":
        return (f'<circle cx="{num(cx - 8)}" cy="{num(cy - 8)}" r="22" {s}/>'
                f'<path d="M{num(cx + 8)} {num(cy + 8)}L{num(cx + 28)} {num(cy + 28)}" fill="none" stroke="{col}" '
                f'stroke-width="7" stroke-linecap="round"/>'
                f'<path d="M{num(cx - 20)} {num(cy - 4)}L{num(cx - 10)} {num(cy - 14)}L{num(cx)} {num(cy - 6)}" {s}/>')
    if kind == "code":
        return F900.text("{ }", 46, cx, cy + 16, col, anchor="middle")
    if kind == "chip":
        pins = ""
        for k in (-14, 0, 14):
            pins += (f'<path d="M{num(cx + k)} {num(cy - 26)}V{num(cy - 34)}M{num(cx + k)} {num(cy + 26)}V{num(cy + 34)}'
                     f'M{num(cx - 26)} {num(cy + k)}H{num(cx - 34)}M{num(cx + 26)} {num(cy + k)}H{num(cx + 34)}" {s}/>')
        return (f'<rect x="{num(cx - 26)}" y="{num(cy - 26)}" width="52" height="52" rx="8" {s}/>'
                f'<rect x="{num(cx - 12)}" y="{num(cy - 12)}" width="24" height="24" rx="4" fill="{col}" fill-opacity=".35" '
                f'stroke="{col}" stroke-width="2"/>{pins}')
    if kind == "core":
        return hexcore(cx, cy, 38, "core")
    if kind == "layers":
        out = ""
        for k, op in ((12, .35), (0, .6), (-12, 1)):
            out += (f'<path d="M{num(cx)} {num(cy + k - 10)}L{num(cx + 22)} {num(cy + k)}L{num(cx)} {num(cy + k + 10)}'
                    f'L{num(cx - 22)} {num(cy + k)}Z" fill="{col}" fill-opacity="{op * .3}" stroke="{col}" '
                    f'stroke-opacity="{op}" stroke-width="2.5" stroke-linejoin="round"/>')
        return out
    if kind == "xbox":
        return (f'<circle cx="{num(cx)}" cy="{num(cy)}" r="22" fill="#0b120c" stroke="{col}" stroke-width="3"/>'
                f'<circle class="pulse" cx="{num(cx)}" cy="{num(cy)}" r="12" fill="{col}" filter="url(#glow)"/>')
    return ""


# ---------------------------------------------------------------- arquitectura del runtime
def runtime():
    H = 720
    b = [card(W, H, "rc")]
    # capa 1: código generado
    b.append(f'<rect x="30" y="30" width="{W - 60}" height="96" rx="18" fill="url(#panel)" stroke="{PS_BLUE}" '
             f'stroke-opacity=".7" stroke-width="2"/>')
    b.append(F700.text("CÓDIGO DEL JUEGO", 17, 56, 68, PS_BLUE, 2.5))
    b.append(sans("generado por PSX2XBOX: una función C por cada función MIPS", 16, 56, 98, MUTED))
    b.append(mono("void f_80010000(void)   void f_80010050(void)   void f_80010060(void)   …", 16, W - 56, 86, GREY, "end"))
    # flechas
    for x, label in ((190, "lw / sw"), (480, "COP2"), (770, "A0 · B0 · C0"), (1060, "destino desconocido")):
        b.append(f'<line class="flow" x1="{x}" y1="132" x2="{x}" y2="182" stroke="{GREEN}" stroke-width="3" '
                 f'marker-end="url(#arrow)"/>')
        b.append(sans(label, 15, x + 14, 162, GREY))
    # capa 2: módulos
    b.append(F700.text("RUNTIME", 15, 34, 214, GREEN, 3))
    b.append(mono("runtime/", 15, 34 + F700.width("RUNTIME", 15, 3) + 14, 214, MUTED))
    mods = [
        ("CPU + INTÉRPRETE", "cpu.c · interp.c", "llamadas, excepciones", "y overlays", "ok"),
        ("MEMORIA", "mem.c", "mapa por páginas;", "detecta código nuevo", "ok"),
        ("GTE", "gte.c", "coprocesador 3D:", "UNR, saturación, FLAG", "ok"),
        ("GPU", "gpu.c · gpu_nv2a.c", "GP0/GP1 dibujados", "por la NV2A", "test"),
        ("DMA / IRQ / TIMERS", "hw.c", "DICR, contadores", "y VBlank 50/60 Hz", "ok"),
        ("MANDO + MEMCARD", "hw.c · config.c", "SIO0 con pulso /ACK", "y archivos .mcd", "ok"),
        ("CD-ROM", "cdrom.c", "comandos de libcd,", "DMA3 y disco.bin", "ok"),
        ("MDEC", "mdec.c", "videos STR: RLE,", "IDCT y YUV → RGB", "ok"),
        ("BIOS EN C", "bios_hle.c", "A0 · B0 · C0, IRQ,", "eventos e InitPad", "ok"),
        ("SPU", "hw.c", "sonido: todavía", "no implementado", "no"),
    ]
    mw, mh, mg = 228, 150, (W - 60 - 5 * 228) / 4
    for i, (t, f, l1, l2, st) in enumerate(mods):
        x = 30 + (i % 5) * (mw + mg)
        y = 232 + (i // 5) * (mh + 18)
        col = {"ok": GREEN, "test": YELLOW, "no": PS_RED}[st]
        op = ".45" if st == "no" else ".6"
        dash = ' stroke-dasharray="6 5"' if st == "no" else ""
        b.append(f'<rect x="{num(x)}" y="{y}" width="{mw}" height="{mh}" rx="16" fill="url(#panel)" stroke="{col}" '
                 f'stroke-opacity="{op}" stroke-width="2"{dash}/>')
        b.append(f'<circle class="blink" cx="{num(x + mw - 22)}" cy="{y + 24}" r="6" fill="{col}"/>')
        b.append(F700.text(t, 14, x + 18, y + 32, TEXT, 1))
        b.append(mono(f, 14, x + 18, y + 60, GREEN if st != "no" else PS_RED))
        b.append(sans(l1, 15, x + 18, y + 96, GREY))
        b.append(sans(l2, 15, x + 18, y + 118, GREY))
    # leyenda
    lx = W - 34
    for col, txt in ((PS_RED, "pendiente"), (YELLOW, "sin probar en consola"), (GREEN, "funciona")):
        w = len(txt) * 7.6 + 30
        lx -= w
        b.append(f'<circle cx="{num(lx + 8)}" cy="208" r="6" fill="{col}"/>')
        b.append(sans(txt, 14, lx + 20, 213, MUTED))
    # flechas al hardware
    for x in (150, 470, 790, 1110):
        b.append(f'<line class="flow" x1="{x}" y1="572" x2="{x}" y2="602" stroke="{GREEN}" stroke-width="3" '
                 f'marker-end="url(#arrow)"/>')
    # capa 3: hardware del Xbox
    hw = [("PENTIUM III", "733 MHz · código nativo"), ("GPU NV2A", "gráficos por hardware"),
          ("DISCO DURO", "disco.bin · memcard*.mcd"), ("MANDO DEL XBOX", "según controles.ini")]
    hwd = (W - 60 - 3 * 18) / 4
    for i, (t, d) in enumerate(hw):
        x = 30 + i * (hwd + 18)
        b.append(f'<rect x="{num(x)}" y="610" width="{num(hwd)}" height="80" rx="16" fill="{GREEN}" fill-opacity=".09" '
                 f'stroke="{GREEN}" stroke-width="2"/>')
        b.append(F900.text(t, 16, x + hwd / 2, 644, GREEN, 2, "middle"))
        b.append(sans(d, 15, x + hwd / 2, 670, GREY, "middle"))
    return document(W, H, "\n".join(b), "Arquitectura del runtime de PSX2XBOX", "")


# ---------------------------------------------------------------- controles
XB_COLORS = {"A": "#43c41b", "B": "#e5323f", "X": "#2f74e8", "Y": "#f2c200"}


def xbox_button(label, x, cy):
    """Botón del mando del Xbox; devuelve (svg, ancho)."""
    if label in XB_COLORS:
        c = XB_COLORS[label]
        return (f'<circle cx="{num(x + 20)}" cy="{num(cy)}" r="20" fill="{c}" fill-opacity=".9"/>'
                f'<circle cx="{num(x + 20)}" cy="{num(cy)}" r="20" fill="none" stroke="#fff" stroke-opacity=".35" stroke-width="2"/>'
                + F900.text(label, 17, x + 20, cy + 6.5, "#fff", anchor="middle"), 40)
    if label in ("BLANCO", "NEGRO"):
        fill, fg = ("#f4f5f7", "#111") if label == "BLANCO" else ("#16181b", "#e3e6ea")
        svg = (f'<circle cx="{num(x + 20)}" cy="{num(cy)}" r="20" fill="{fill}" stroke="#8d96a0" stroke-width="2"/>')
        svg += F700.text(label, 13, x + 50, cy + 5, TEXT, 1.5)
        return svg, 50 + F700.width(label, 13, 1.5)
    tw = F700.width(label, 13, 1.5)
    return (f'<rect x="{num(x)}" y="{num(cy - 18)}" width="{num(tw + 28)}" height="36" rx="10" fill="{PANEL2}" '
            f'stroke="{GREY}" stroke-opacity=".6" stroke-width="2"/>' + F700.text(label, 13, x + 14, cy + 5, TEXT, 1.5),
            tw + 28)


def controls():
    H = 600
    b = [card(W, H, "cc")]
    rows = [[("cross", "Cruz", ["A"]), ("circ", "Círculo", ["B"]), ("sq", "Cuadrado", ["X"]),
             ("tri", "Triángulo", ["Y"]), ("L1", "", ["BLANCO"]), ("R1", "", ["NEGRO"])],
            [("L2", "", ["LT"]), ("R2", "", ["RT"]), ("START", "", ["START"]), ("SELECT", "", ["BACK"]),
             ("CRUCETA", "", ["CRUCETA", "STICK IZQ."]), ("L3 / R3", "", ["CLIC STICKS"])]]
    colx = (40, 660)
    for c, x0 in enumerate(colx):
        b.append(F700.text("PLAYSTATION", 13, x0 + 6, 52, MUTED, 3))
        b.append(F700.text("XBOX", 13, x0 + 282, 52, GREEN, 3))
        for r, (kind, name, xb) in enumerate(rows[c]):
            cy = 96 + r * 64
            b.append(f'<rect x="{x0}" y="{cy - 28}" width="580" height="56" rx="14" fill="{PANEL}" fill-opacity=".85" '
                     f'stroke="{BORDER}" stroke-width="1.5"/>')
            sym = dict(SYMBOLS).get(kind)
            if sym:
                b.append(symbol(kind, x0 + 34, cy, 15, sym, 4))
                b.append(sans(name, 19, x0 + 64, cy + 7, TEXT, weight=600))
            else:
                tw = F700.width(kind, 14, 1.5)
                b.append(f'<rect x="{x0 + 14}" y="{cy - 16}" width="{num(tw + 24)}" height="32" rx="8" fill="none" '
                         f'stroke="{GREY}" stroke-opacity=".7" stroke-width="2"/>')
                b.append(F700.text(kind, 14, x0 + 26, cy + 5.5, TEXT, 1.5))
            b.append(f'<line class="flow" x1="{x0 + 196}" y1="{cy}" x2="{x0 + 266}" y2="{cy}" stroke="{GREEN}" '
                     f'stroke-width="3" marker-end="url(#arrow)"/>')
            x = x0 + 282
            for k, lab in enumerate(xb):
                if k:
                    b.append(F700.text("+", 16, x + 4, cy + 6, MUTED))
                    x += 26
                svg, w = xbox_button(lab, x, cy)
                b.append(svg)
                x += w + 10
    # combinación de salida
    y = 508
    b.append(f'<rect x="40" y="{y - 30}" width="{W - 80}" height="64" rx="16" fill="{PS_RED}" fill-opacity=".07" '
             f'stroke="{PS_RED}" stroke-opacity=".6" stroke-width="2"/>')
    b.append(F700.text("VOLVER AL DASHBOARD", 15, 66, y + 7, PS_RED, 2.5))
    x = 66 + F700.width("VOLVER AL DASHBOARD", 15, 2.5) + 40
    for k, lab in enumerate(["BACK", "START", "LT", "RT"]):
        if k:
            b.append(F700.text("+", 16, x + 2, y + 6, MUTED))
            x += 24
        svg, w = xbox_button(lab, x, y)
        b.append(svg)
        x += w + 10
    b.append(sans("todos a la vez", 17, x + 14, y + 6, MUTED))
    b.append(sans("Se cambia en la pestaña Controles o en controles.ini, también desde el propio Xbox.",
                  16, W / 2, H - 22, MUTED, "middle"))
    return document(W, H, "\n".join(b), "Controles por defecto: botones de PlayStation y su botón del Xbox", "")


# ---------------------------------------------------------------- pie
def footer():
    H = 190
    b = [card(W, H, "fc"), sweep(W, H, "fc"), logo(40, 25, 140, "lf")]
    b.append(F900.parts(TITLE_PARTS, 46, 200, 92, 3))
    b.append(F700.text("DESARROLLADO POR RATERITO66", 16, 202, 128, GREEN, 3))
    b.append(sans("Hecho para los que todavía enchufan el Xbox clásico.", 17, 202, 160, MUTED))
    for i, (kind, col) in enumerate(SYMBOLS):
        b.append(f'<g class="float d{i}">{symbol(kind, 1000 + i * 60, 95, 20, col, 5)}</g>')
    return document(W, H, "\n".join(b), "PSX2XBOX, desarrollado por raterito66", SWEEP_DEF)


def main():
    os.makedirs(OUT, exist_ok=True)
    files = {"banner.svg": banner(), "flujo.svg": pipeline(), "runtime.svg": runtime(),
             "controles.svg": controls(), "pie.svg": footer()}
    for i, (slug, title, sub) in enumerate(SECTIONS):
        files[f"seccion-{slug}.svg"] = section(i, slug, title, sub)
    for i, (slug, label) in enumerate(NAV):
        files[f"boton-{slug}.svg"] = nav_button(i, label)
    for name, data in files.items():
        with open(os.path.join(OUT, name), "w", encoding="utf-8", newline="\n") as fh:
            fh.write(data)
    print(f"{len(files)} imágenes en {os.path.relpath(OUT, ROOT)}")


if __name__ == "__main__":
    main()
