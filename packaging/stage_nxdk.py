"""Copia de nxdk solo lo necesario para compilar: cabeceras y librerías ya
compiladas (.lib). Uso: stage_nxdk.py <nxdk_dir> <destino>"""
import os, shutil, sys
src, dst = sys.argv[1], sys.argv[2]
KEEP = (".h", ".hpp", ".inc", ".inl", ".def", ".lib", ".txt", ".md")
n = size = 0
for root, dirs, files in os.walk(os.path.join(src, "lib")):
    dirs[:] = [d for d in dirs if d not in (".git", "test", "tests", "docs", "doc", "examples", "Xcode", "VisualC", "android-project")]
    for f in files:
        low = f.lower()
        if low.endswith(KEEP) or "license" in low or low == "copying":
            if low.endswith((".txt", ".md")) and "license" not in low and low != "copying":
                continue
            s = os.path.join(root, f)
            d = os.path.join(dst, "lib", os.path.relpath(s, os.path.join(src, "lib")))
            os.makedirs(os.path.dirname(d), exist_ok=True)
            shutil.copy2(s, d)
            n += 1; size += os.path.getsize(s)
for lic in ("LICENSES", "README.md"):
    p = os.path.join(src, lic)
    if os.path.isdir(p): shutil.copytree(p, os.path.join(dst, lic), dirs_exist_ok=True)
    elif os.path.isfile(p): shutil.copy2(p, dst)
print(f"{n} archivos, {size/1e6:.1f} MB")
