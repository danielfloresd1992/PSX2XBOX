"""Arma la carpeta de instalación de Windows y genera el instalador con NSIS.

Uso:
  python build_installer.py --python <python-windows> --wheels <carpeta .whl> \
      --llvm <LLVM extraído> --nxdk <nxdk compilado> --tools <cxbe.exe/extract-xiso.exe>

Todo el proceso corre en Linux (o Windows): no ejecuta binarios de Windows."""
import argparse, glob, os, shutil, subprocess, sys, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))

ap = argparse.ArgumentParser()
ap.add_argument("--python", required=True, help="Python para Windows (carpeta con pythonw.exe)")
ap.add_argument("--wheels", required=True)
ap.add_argument("--llvm", required=True, help="LLVM para Windows (con bin/clang.exe)")
ap.add_argument("--nxdk", required=True, help="nxdk con las librerías ya compiladas")
ap.add_argument("--tools", required=True, help="carpeta con cxbe.exe y extract-xiso.exe")
ap.add_argument("--out", default=os.path.join(HERE, "build"))
a = ap.parse_args()

stage = os.path.join(a.out, "stage", "PSX2XBOX")
if os.path.isdir(os.path.join(a.out, "stage")):
    shutil.rmtree(os.path.join(a.out, "stage"))
os.makedirs(stage)


def copy(src, dst, ignore=None):
    if os.path.isdir(src):
        shutil.copytree(src, dst, ignore=ignore, dirs_exist_ok=True)
    else:
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copy2(src, dst)


# 1. Python integrado (sin tkinter, tests ni símbolos)
print("· Python para Windows")
copy(a.python, os.path.join(stage, "python"),
     ignore=shutil.ignore_patterns("*.pdb", "__pycache__", "test", "idlelib", "tkinter", "turtledemo", "ensurepip",
                                   "tcl", "include", "libs", "Scripts", "_tkinter.pyd", "tcl86t.dll", "tk86t.dll"))
sp = os.path.join(stage, "python", "Lib", "site-packages")
for d in ("pip", *glob.glob(os.path.join(sp, "pip-*"))):
    shutil.rmtree(os.path.join(sp, d) if not os.path.isabs(d) else d, ignore_errors=True)
for whl in glob.glob(os.path.join(a.wheels, "*.whl")):
    print("  wheel", os.path.basename(whl))
    zipfile.ZipFile(whl).extractall(sp)

# recortar Qt: solo Core/Gui/Widgets/Svg y los plugins necesarios
qt = os.path.join(sp, "PySide6")
keep_pyd = {"QtCore.pyd", "QtGui.pyd", "QtWidgets.pyd", "QtSvg.pyd", "QtSvgWidgets.pyd"}
keep_dll_prefix = ("Qt6Core", "Qt6Gui", "Qt6Widgets", "Qt6Svg", "pyside6.abi3", "msvcp", "vcruntime", "concrt", "vccorlib", "vcomp", "vcamp")
for n in os.listdir(qt):
    p = os.path.join(qt, n)
    low = n.lower()
    if n.endswith(".pyd") and n not in keep_pyd:
        os.remove(p)
    elif low.endswith(".dll") and not n.startswith(keep_dll_prefix):
        os.remove(p)
    elif low.endswith((".exe", ".pyi", ".lib")):
        os.remove(p)
    elif os.path.isdir(p) and n in ("qml", "doc", "resources", "include", "typesystems", "glue", "scripts", "metatypes", "examples"):
        shutil.rmtree(p)
plug = os.path.join(qt, "plugins")
for n in os.listdir(plug):
    if n not in ("platforms", "styles", "imageformats", "iconengines"):
        shutil.rmtree(os.path.join(plug, n))
for f in glob.glob(os.path.join(plug, "imageformats", "qpdf.dll")):
    os.remove(f)
tr = os.path.join(qt, "translations")
if os.path.isdir(tr):
    for n in os.listdir(tr):
        if n not in ("qt_es.qm", "qtbase_es.qm"):
            p = os.path.join(tr, n)
            shutil.rmtree(p) if os.path.isdir(p) else os.remove(p)

# 2. aplicación
print("· Aplicación")
copy(os.path.join(ROOT, "psx2xbox"), os.path.join(stage, "app", "psx2xbox"),
     ignore=shutil.ignore_patterns("__pycache__", "*.pyc"))
copy(os.path.join(HERE, "run.py"), os.path.join(stage, "app", "run.py"))
copy(os.path.join(ROOT, "runtime"), os.path.join(stage, "runtime"),
     ignore=shutil.ignore_patterns("*.o", "*.obj", "*.d"))
copy(os.path.join(HERE, "PSX2XBOX.exe"), os.path.join(stage, "PSX2XBOX.exe"))
for doc in ("LEEME.txt",):
    if os.path.exists(os.path.join(ROOT, doc)):
        copy(os.path.join(ROOT, doc), os.path.join(stage, doc))

# 3. compilador integrado
print("· Compilador integrado (LLVM + nxdk + herramientas)")
tc = os.path.join(stage, "toolchain")
for exe in ("clang.exe", "lld-link.exe"):
    copy(os.path.join(a.llvm, "bin", exe), os.path.join(tc, "llvm", "bin", exe))
inc = glob.glob(os.path.join(a.llvm, "lib", "clang", "*", "include"))[0]
ver = os.path.basename(os.path.dirname(inc))
copy(inc, os.path.join(tc, "llvm", "lib", "clang", ver, "include"))
if os.path.exists(os.path.join(a.llvm, "LICENSE.TXT")):
    copy(os.path.join(a.llvm, "LICENSE.TXT"), os.path.join(tc, "llvm", "LICENSE.TXT"))
subprocess.check_call([sys.executable, os.path.join(ROOT, "packaging", "stage_nxdk.py"), a.nxdk, os.path.join(tc, "nxdk")])
for exe in ("cxbe.exe", "extract-xiso.exe"):
    copy(os.path.join(a.tools, exe), os.path.join(tc, "nxdk", "tools", exe))

# 4. instalador
print("· Instalador NSIS")
for f in ("installer.nsi", "LICENCIAS.txt", "welcome.bmp", "header.bmp"):
    copy(os.path.join(HERE, f), os.path.join(a.out, f))
copy(os.path.join(ROOT, "psx2xbox", "assets", "psx2xbox.ico"), os.path.join(a.out, "psx2xbox.ico"))
subprocess.check_call(["makensis", "-V2", "-DSTAGE=stage/PSX2XBOX", "installer.nsi"], cwd=a.out)
out = glob.glob(os.path.join(a.out, "PSX2XBOX-Setup-*.exe"))[0]
print("Instalador:", out, f"{os.path.getsize(out) / 1e6:.1f} MB")
