"""Flujo completo: disco de PS1 -> análisis -> C -> XBE/ISO del Xbox."""
from __future__ import annotations
import datetime
import json
import os
import re
import shutil
from dataclasses import dataclass, field

from .disc import open_disc, Disc, region_of
from .psxexe import parse_exe, PsxExe
from .analyzer import Analyzer, AnalysisResult
from .codegen import generate
from .assets import extract_all
from .toolchain import find_toolchain, build_xbe, runtime_dir

APP_NAME = "PSX2XBOX"
APP_VERSION = "0.1.0"
APP_AUTHOR = "raterito66"

# botones de PS1 (clave en controles.ini, nombre visible)
PS_BUTTONS = [
    ("cruz", "✕ Cruz"), ("circulo", "○ Círculo"), ("cuadrado", "□ Cuadrado"), ("triangulo", "△ Triángulo"),
    ("l1", "L1"), ("r1", "R1"), ("l2", "L2"), ("r2", "R2"),
    ("start", "Start"), ("select", "Select"),
    ("arriba", "↑ Arriba"), ("abajo", "↓ Abajo"), ("izquierda", "← Izquierda"), ("derecha", "→ Derecha"),
    ("l3", "L3"), ("r3", "R3"),
]
XBOX_BUTTONS = ["A", "B", "X", "Y", "NEGRO", "BLANCO", "LT", "RT", "START", "BACK",
                "STICK_IZQ_CLICK", "STICK_DER_CLICK", "DPAD_ARRIBA", "DPAD_ABAJO", "DPAD_IZQUIERDA", "DPAD_DERECHA",
                "STICK_IZQ_ARRIBA", "STICK_IZQ_ABAJO", "STICK_IZQ_IZQUIERDA", "STICK_IZQ_DERECHA",
                "STICK_DER_ARRIBA", "STICK_DER_ABAJO", "STICK_DER_IZQUIERDA", "STICK_DER_DERECHA"]
DEFAULT_CONTROLS = {
    "cruz": "A", "circulo": "B", "cuadrado": "X", "triangulo": "Y",
    "l1": "BLANCO", "r1": "NEGRO", "l2": "LT", "r2": "RT",
    "start": "START", "select": "BACK",
    "arriba": "DPAD_ARRIBA", "abajo": "DPAD_ABAJO", "izquierda": "DPAD_IZQUIERDA", "derecha": "DPAD_DERECHA",
    "l3": "STICK_IZQ_CLICK", "r3": "STICK_DER_CLICK",
    "stick_izquierdo_como_dpad": "si", "salir": "BACK+START+LT+RT",
}


@dataclass
class GameInfo:
    disc: Disc
    exe: PsxExe
    game_id: str
    title: str
    region: str
    exe_size: int
    files: int
    analysis: AnalysisResult | None = None


@dataclass
class BuildOptions:
    out_root: str
    make_xbe: bool = True
    make_iso: bool = True
    extract_assets: bool = False
    title: str = ""
    controls: dict = field(default_factory=lambda: dict(DEFAULT_CONTROLS))
    memcard1: str = "memcard1.mcd"
    memcard2: str = "memcard2.mcd"
    toolchain_dir: str | None = None


def safe_name(s: str) -> str:
    s = re.sub(r"[^A-Za-z0-9 _\-]", "", s).strip()
    return s[:40] or "Juego"


def load_game(path: str, log=print, progress=None) -> GameInfo:
    disc = open_disc(path, progress=progress, log=log)
    exe = parse_exe(disc.boot_exe())
    title = disc.volume_id.replace("_", " ").title() if disc.volume_id else disc.game_id
    info = GameInfo(disc, exe, disc.game_id, title, region_of(disc.game_id), len(exe.body),
                    len([f for f in disc.files if not f.is_dir]))
    log(f"Juego: {info.game_id} — región {info.region} (sin bloqueo de región)")
    log(f"Ejecutable: {disc.boot_path} — {info.exe_size // 1024} KB, entrada 0x{exe.pc:08X}")
    return info


def analyze(info: GameInfo, log=print) -> AnalysisResult:
    info.analysis = Analyzer(info.exe, log=log).run()
    return info.analysis


def write_controls_ini(path: str, controls: dict, memcard1: str, memcard2: str, game: str):
    lines = [
        f"; Controles de {game} — generado por {APP_NAME} (desarrollado por {APP_AUTHOR})",
        "; Puedes editar este archivo directamente en el disco duro del Xbox.",
        "; Botones del Xbox: " + ", ".join(XBOX_BUTTONS),
        "; Varios botones para una acción: A+B  (todos)  o  A,B  (cualquiera)",
        "", "[mando]",
    ]
    for key, _ in PS_BUTTONS:
        lines.append(f"{key} = {controls.get(key, DEFAULT_CONTROLS[key])}")
    lines.append(f"stick_izquierdo_como_dpad = {controls.get('stick_izquierdo_como_dpad', 'si')}")
    lines.append(f"; combinación para volver al dashboard")
    lines.append(f"salir = {controls.get('salir', DEFAULT_CONTROLS['salir'])}")
    lines += ["", "[memcard]", "; memory cards guardadas en la carpeta del juego (formato .mcd estándar)",
              f"slot1 = {memcard1}", f"slot2 = {memcard2}", ""]
    with open(path, "w", encoding="utf-8", newline="\r\n") as fh:
        fh.write("\n".join(lines))


def write_readme(path: str, title: str, info: GameInfo):
    lines = [
        f"{title} ({info.game_id}) — generado por {APP_NAME} {APP_VERSION} (desarrollado por {APP_AUTHOR})",
        "",
        "Copia esta carpeta completa al disco duro del Xbox (por ejemplo E:\\Games\\) y",
        "lánzala desde el dashboard. Archivos:",
        "  default.xbe    el juego traducido a código del Xbox",
        "  disco.bin      datos del CD (no lo borres: el juego lee de aquí)",
        "  controles.ini  mapeo del mando (se puede editar)",
        "  memcard1.mcd / memcard2.mcd  partidas guardadas (se crean al guardar)",
        "",
        "Si usas la versión ISO (XISO), las partidas se guardan en E:\\UDATA\\PSX2XBOX\\" + info.game_id,
        "porque la ISO es de solo lectura.",
        "",
        "Volver al dashboard: BACK + START + LT + RT.",
    ]
    with open(path, "w", encoding="utf-8", newline="\r\n") as fh:
        fh.write("\n".join(lines) + "\n")


def build_game(info: GameInfo, opts: BuildOptions, log=print, progress=None, cancel=lambda: False) -> dict:
    """Ejecuta todo el proceso y devuelve las rutas generadas."""
    def step(p, msg=""):
        if progress:
            progress(p, msg)

    title = safe_name(opts.title or info.title)
    stamp = datetime.datetime.now().strftime("%Y%m%d-%H%M")
    out = os.path.join(opts.out_root, f"{safe_name(info.game_id)}_{stamp}")
    os.makedirs(out, exist_ok=True)
    src = os.path.join(out, "fuente")
    os.makedirs(src, exist_ok=True)
    log(f"Carpeta del build: {out}")

    # 1. análisis
    step(0.02, "Analizando código MIPS")
    if info.analysis is None:
        analyze(info, log)
    if cancel():
        raise RuntimeError("Cancelado")

    # 2. traducción a C
    step(0.10, "Traduciendo MIPS a C")
    log("Traduciendo instrucciones MIPS R3000A a C…")
    gen = generate(info.analysis, os.path.join(src, "recomp"), info.game_id, log=log)

    # 3. runtime
    rt_src = runtime_dir()
    rt_dst = os.path.join(src, "runtime")
    shutil.copytree(rt_src, rt_dst, dirs_exist_ok=True,
                    ignore=shutil.ignore_patterns("*.o", "*.obj", "*.d", "Makefile*"))

    # 4. recursos
    assets = None
    if opts.extract_assets and info.disc.sectors is not None:
        step(0.15, "Extrayendo texturas y sonidos")
        log("Extrayendo texturas y sonidos del disco…")
        assets = extract_all(info.disc, os.path.join(out, "recursos"), log=log,
                             progress=lambda p, m: step(0.15 + 0.2 * p, f"Recursos: {m}"), cancel=cancel)
    if cancel():
        raise RuntimeError("Cancelado")

    # 5. configuración del mando / memory card
    ini = os.path.join(out, "controles.ini")
    write_controls_ini(ini, opts.controls, opts.memcard1, opts.memcard2, title)

    # 6. compilación para Xbox
    tc = find_toolchain(opts.toolchain_dir)
    result = {"out": out, "title": title, "xbe_dir": None, "iso": None, "assets": assets, "functions": gen["functions"]}
    if opts.make_xbe or opts.make_iso:
        step(0.36, "Compilando para Xbox")
        # la ISO se crea al final, cuando la carpeta ya tiene también los datos del disco
        r = build_xbe(tc, src, title, True, False, [ini], log=log,
                      progress=lambda p, m: step(0.36 + 0.44 * p, f"Compilando: {m}"), cancel=cancel)
        # carpeta final lista para copiar al Xbox:
        #   <out>/<Título>/default.xbe   ejecutable (código del juego traducido + runtime)
        #                  disco.bin     datos del CD (los lee la unidad de CD emulada)
        #                  controles.ini mapeo del mando
        #                  memcard*.mcd  se crean en la primera partida guardada
        final = os.path.join(out, title)
        if os.path.exists(final):
            shutil.rmtree(final)
        shutil.move(r["xbe_dir"], final)
        if info.disc.sectors is not None:
            step(0.82, "Copiando los datos del disco")
            log("Copiando los datos del CD (disco.bin) a la carpeta del juego…")
            n = info.disc.export_raw_image(os.path.join(final, "disco.bin"),
                                           progress=lambda p: step(0.82 + 0.08 * p, "Datos del disco"),
                                           cancel=cancel)
            log(f"  disco.bin: {n} sectores ({n * 2352 // (1024 * 1024)} MB)")
        else:
            log("Aviso: el juego se cargó como .exe suelto, sin disco. Si el juego lee archivos del CD, "
                "abre la imagen completa (.cue/.bin/.iso) en lugar del .exe.")
        write_readme(os.path.join(final, "LEEME.txt"), title, info)
        missing = [n for n in ("default.xbe", "controles.ini") if not os.path.isfile(os.path.join(final, n))]
        if missing:
            raise RuntimeError("La carpeta del juego quedó incompleta, falta: " + ", ".join(missing))
        if opts.make_iso:
            step(0.92, "Creando la ISO del Xbox")
            from .toolchain import make_xiso
            result["iso"] = make_xiso(tc, final, os.path.join(out, title + ".iso"), log)
        if opts.make_xbe:
            result["xbe_dir"] = final
        else:
            shutil.rmtree(final, ignore_errors=True)
        shutil.rmtree(os.path.join(src, "obj"), ignore_errors=True)

    # 7. informe
    st = info.analysis.stats
    report = {
        "aplicacion": f"{APP_NAME} {APP_VERSION} — desarrollado por {APP_AUTHOR}",
        "juego": info.game_id, "titulo": title, "region": info.region,
        "ejecutable": info.disc.boot_path, "fecha": stamp,
        "funciones": st["funciones"], "instrucciones": st["instrucciones"],
        "tablas_de_saltos": st["tablas_de_saltos"], "saltos_indirectos": st["saltos_indirectos"],
        "cobertura_pct": round(st["cobertura"], 1), "avisos": info.analysis.warnings,
        "xbe": result["xbe_dir"], "iso": result["iso"], "recursos": assets,
    }
    with open(os.path.join(out, "informe.json"), "w", encoding="utf-8") as fh:
        json.dump(report, fh, indent=2, ensure_ascii=False)
    result["report"] = report
    step(1.0, "Listo")
    log("✔ Build terminado")
    return result
