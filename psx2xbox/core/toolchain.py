"""Localiza el compilador integrado (clang + lld-link + nxdk + cxbe + extract-xiso)
y compila el código generado hasta obtener default.xbe y la ISO del Xbox,
sin make ni bash (funciona igual en Windows y en Linux)."""
from __future__ import annotations
import os
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass

IS_WIN = sys.platform.startswith("win")
EXE = ".exe" if IS_WIN else ""

# librerías de nxdk que necesita el runtime (mismo orden que el Makefile de nxdk con SDL)
NXDK_LIBS = [
    "xboxkrnl/libxboxkrnl.lib", "libpdclib.lib", "winmm.lib", "libwinapi.lib", "libnxdk_hal.lib",
    "libnxdk.lib", "libnxdk_automount_d.lib", "libpbkit.lib", "nxdk_usb.lib", "libxboxrt.lib",
    "libzlib.lib", "libSDL2.lib",
]


def app_dir() -> str:
    if getattr(sys, "frozen", False):
        return os.path.dirname(sys.executable)
    return os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def runtime_dir() -> str:
    """Carpeta con el runtime en C (se copia a cada build)."""
    for cand in (os.path.join(app_dir(), "runtime"), os.path.join(app_dir(), "..", "runtime")):
        if os.path.isfile(os.path.join(cand, "psxrt.h")):
            return os.path.abspath(cand)
    raise FileNotFoundError("No se encuentra la carpeta 'runtime' de PSX2XBOX")


@dataclass
class Toolchain:
    clang: str
    lld_link: str
    nxdk: str
    cxbe: str
    xiso: str

    def problems(self) -> list[str]:
        out = []
        for name, p in (("clang", self.clang), ("lld-link", self.lld_link), ("cxbe", self.cxbe), ("extract-xiso", self.xiso)):
            if not p or not os.path.isfile(p):
                out.append(f"falta {name}")
        for lib in NXDK_LIBS:
            if not os.path.isfile(os.path.join(self.nxdk, "lib", lib)):
                out.append(f"falta la librería nxdk {lib}")
                break
        return out

    @property
    def ok(self) -> bool:
        return not self.problems()


def find_toolchain(custom_dir: str | None = None) -> Toolchain:
    """Busca primero el toolchain integrado (carpeta 'toolchain' junto a la app)."""
    roots = [d for d in (custom_dir, os.path.join(app_dir(), "toolchain"), os.path.join(app_dir(), "..", "toolchain")) if d]
    for root in roots:
        tc = Toolchain(
            clang=os.path.join(root, "llvm", "bin", "clang" + EXE),
            lld_link=os.path.join(root, "llvm", "bin", "lld-link" + EXE),
            nxdk=os.path.join(root, "nxdk"),
            cxbe=os.path.join(root, "nxdk", "tools", "cxbe" + EXE),
            xiso=os.path.join(root, "nxdk", "tools", "extract-xiso" + EXE),
        )
        if tc.ok:
            return tc
    # instalación de desarrollo: herramientas del sistema + NXDK_DIR
    nx = os.environ.get("NXDK_DIR", "")
    return Toolchain(
        clang=shutil.which("clang") or "",
        lld_link=shutil.which("lld-link") or "",
        nxdk=nx,
        cxbe=os.path.join(nx, "tools", "cxbe", "cxbe" + EXE) if nx else "",
        xiso=os.path.join(nx, "tools", "extract-xiso", "build", "extract-xiso" + EXE) if nx else "",
    )


def _run(cmd: list[str], cwd: str | None = None) -> tuple[int, str]:
    kw = {}
    if IS_WIN:
        kw["creationflags"] = 0x08000000  # CREATE_NO_WINDOW: sin ventanas de consola
    p = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, errors="replace", **kw)
    return p.returncode, (p.stdout or "") + (p.stderr or "")


def cflags(tc: Toolchain, includes: list[str]) -> list[str]:
    L = os.path.join(tc.nxdk, "lib")
    f = [
        "-target", "i386-pc-win32", "-march=pentium3", "-ffreestanding", "-nostdlib", "-fno-builtin",
        "-nostdlibinc",   # en Windows: no mezclar cabeceras de Visual Studio/Windows SDK
        "-I" + L, "-I" + os.path.join(L, "xboxrt", "libc_extensions"),
        "-isystem", os.path.join(L, "pdclib", "include"),
        "-I" + os.path.join(L, "pdclib", "platform", "xbox", "include"),
        "-I" + os.path.join(L, "winapi"), "-I" + os.path.join(L, "xboxrt", "vcruntime"),
        "-Wno-builtin-macro-redefined", "-DNXDK", "-D__STDC__=1", "-U__STDC_NO_THREADS__",
        "-I" + os.path.join(L, "sdl", "SDL2", "include"), "-I" + os.path.join(L, "sdl"), "-DXBOX",
        "-O2", "-w", "-fno-strict-aliasing",
    ]
    for inc in includes:
        f.append("-I" + inc)
    return f


def build_xbe(tc: Toolchain, build_dir: str, title: str, make_xbe_folder: bool, make_iso: bool,
              extra_files: list[str], log=print, progress=None, cancel=lambda: False, jobs: int | None = None) -> dict:
    """Compila build_dir/runtime/*.c + build_dir/recomp/*.c -> XBE (+ ISO)."""
    probs = tc.problems()
    if probs:
        raise RuntimeError("Compilador incompleto: " + ", ".join(probs))
    srcs = []
    for sub in ("runtime", "recomp"):
        d = os.path.join(build_dir, sub)
        for n in sorted(os.listdir(d)):
            if n.endswith(".c") and n != "plat_host.c":
                srcs.append(os.path.join(d, n))
    objdir = os.path.join(build_dir, "obj")
    os.makedirs(objdir, exist_ok=True)
    flags = cflags(tc, [os.path.join(build_dir, "runtime"), os.path.join(build_dir, "recomp")])
    jobs = jobs or max(1, (os.cpu_count() or 2))
    done = [0]
    errors = []

    def compile_one(src):
        if cancel():
            return None
        obj = os.path.join(objdir, os.path.splitext(os.path.basename(src))[0] + ".obj")
        if os.path.exists(obj) and os.path.getmtime(obj) >= os.path.getmtime(src):
            code, out = 0, ""
        else:
            code, out = _run([tc.clang] + flags + ["-c", src, "-o", obj])
        done[0] += 1
        if progress:
            progress(done[0] / (len(srcs) + 2), os.path.basename(src))
        if code != 0:
            errors.append(f"{os.path.basename(src)}:\n{out[-4000:]}")
        return obj

    log(f"Compilando {len(srcs)} archivos C para el Xbox (Pentium III) con {jobs} hilos…")
    with ThreadPoolExecutor(max_workers=jobs) as ex:
        objs = list(ex.map(compile_one, srcs))
    if cancel():
        raise RuntimeError("Compilación cancelada")
    if errors:
        raise RuntimeError("Error de compilación:\n" + "\n".join(errors[:3]))

    exe = os.path.join(build_dir, "obj", "main.exe")
    libs = [os.path.join(tc.nxdk, "lib", l) for l in NXDK_LIBS]
    rsp = os.path.join(objdir, "link.rsp")
    with open(rsp, "w") as fh:
        for a in ["-machine:X86", "-subsystem:windows", "-fixed", "-base:0x00010000", "-stack:1048576",
                  "-merge:.edata=.edataxb", "-include:_automount_d_drive", "-out:" + exe] + objs + libs:
            fh.write('"' + a.replace("\\", "/") + '"\n')
    log("Enlazando con las librerías de nxdk…")
    code, out = _run([tc.lld_link, "@" + rsp])
    if code != 0:
        raise RuntimeError("Error al enlazar:\n" + out[-4000:])
    if progress:
        progress((len(srcs) + 1) / (len(srcs) + 2), "XBE")

    xbe_dir = os.path.join(build_dir, "xbe")
    os.makedirs(xbe_dir, exist_ok=True)
    xbe = os.path.join(xbe_dir, "default.xbe")
    code, out = _run([tc.cxbe, "-OUT:" + xbe, "-TITLE:" + title[:40], exe])
    if code != 0 or not os.path.exists(xbe):
        raise RuntimeError("cxbe no pudo generar el XBE:\n" + out[-2000:])
    for f in extra_files:
        shutil.copy2(f, xbe_dir)
    result = {"xbe_dir": xbe_dir, "xbe": xbe, "iso": None}
    log(f"XBE generado: {os.path.getsize(xbe) // 1024} KB")
    if make_iso:
        safe = "".join(c for c in title if c.isalnum() or c in " -_").strip() or "juego"
        result["iso"] = make_xiso(tc, xbe_dir, os.path.join(build_dir, safe + ".iso"), log)
    if not make_xbe_folder:
        result["xbe_dir"] = None
    if progress:
        progress(1.0, "listo")
    return result


def make_xiso(tc: Toolchain, folder: str, iso: str, log=print) -> str:
    """Crea la XISO a partir de una carpeta ya completa (default.xbe + datos)."""
    if os.path.exists(iso):
        os.remove(iso)
    code, out = _run([tc.xiso, "-c", folder, iso])
    if code != 0 or not os.path.exists(iso):
        raise RuntimeError("extract-xiso no pudo crear la ISO:\n" + out[-2000:])
    log(f"ISO del Xbox generada: {os.path.basename(iso)} ({os.path.getsize(iso) // (1024 * 1024)} MB)")
    return iso
