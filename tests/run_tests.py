"""Batería de pruebas de PSX2XBOX (en PC). Uso: python tests/run_tests.py

Compila los programas de prueba de PS1 (necesita clang con soporte MIPS),
los recompila a C, los ejecuta con el runtime en modo PC y compara resultados."""
import glob, os, re, subprocess, sys, tempfile, shutil

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, ROOT)
sys.path.insert(0, os.path.join(ROOT, "tests", "ps1"))
from psx2xbox.core.psxexe import parse_exe
from psx2xbox.core.analyzer import Analyzer
from psx2xbox.core.codegen import generate
from build_ps1 import build as build_ps1_exe, host_cc

T = os.path.join(ROOT, "tests", "ps1")
RT = os.path.join(ROOT, "runtime")
EXE = ".exe" if os.name == "nt" else ""
ok_all = True


def build_ps1(name, *srcs):
    d = tempfile.mkdtemp(prefix="ps1_", dir=work)
    return build_ps1_exe(os.path.join(d, name), list(srcs))


def recompile(exe_path, work_dir):
    """Recompila el PS-X EXE a C y lo compila con el runtime de PC (sin make)."""
    exe = parse_exe(open(exe_path, "rb").read())
    res = Analyzer(exe, log=lambda m: None).run()
    rec = os.path.join(work_dir, "recomp")
    generate(res, rec, "TEST", log=lambda m: None)
    srcs = [s for s in glob.glob(os.path.join(RT, "*.c")) if not s.endswith(("plat_xbox.c",))]
    srcs += glob.glob(os.path.join(rec, "*.c"))
    out = os.path.join(work_dir, "psx_host" + EXE)
    p = subprocess.run(host_cc() + ["-O2", "-w", "-fno-strict-aliasing", "-I" + RT, "-I" + rec, "-o", out] + srcs,
                       capture_output=True, text=True)
    if p.returncode:
        raise RuntimeError("Error compilando el runtime de PC:\n" + p.stderr[-3000:])
    return out


def run(binary, env_extra=None, cwd=None):
    env = dict(os.environ, PSX_FRAMES="0")
    env.update(env_extra or {})
    try:
        p = subprocess.run([binary], capture_output=True, text=True, env=env, cwd=cwd, timeout=120)
    except subprocess.TimeoutExpired as e:   # colgado: cuenta como fallo, no aborta las pruebas
        out = e.stdout.decode(errors="replace") if isinstance(e.stdout, bytes) else (e.stdout or "")
        return -1, out + "\n[tiempo agotado]\n"
    return p.returncode, p.stdout


def check(name, cond, detail=""):
    global ok_all
    print(f"  [{'OK' if cond else 'FALLA'}] {name} {detail}")
    ok_all &= bool(cond)


work = tempfile.mkdtemp(prefix="psx2xbox_test_")
try:
    print("CPU (recompilado y con intérprete) vs ejecución nativa:")
    exe = build_ps1("cpu_test", os.path.join(T, "cpu", "cpu_test.c"))
    host = recompile(exe, os.path.join(work, "cpu"))
    subprocess.run(host_cc() + ["-DNATIVE", "-O2", "-o", os.path.join(work, "native" + EXE),
                                os.path.join(T, "cpu", "cpu_test.c")], check=True)
    expected = subprocess.run([os.path.join(work, "native" + EXE)], capture_output=True, text=True).stdout
    expected = expected.replace("\r\n", "\n")
    for mode, env in (("recompilado", {}), ("intérprete", {"PSX_INTERP": "1"})):
        code, out = run(host, env)
        got = "".join(l + "\n" for l in out.splitlines() if not l.startswith("["))
        check(f"cpu_test {mode}", got == expected and code == 7, f"(código {code})")

    print("Casos propios del R3000A (load delay, división por cero, lwl/lwr, saltos indirectos…):")
    exe = build_ps1("asm_test", os.path.join(T, "cpu", "asm_main.c"), os.path.join(T, "cpu", "asm_test.s"))
    host = recompile(exe, os.path.join(work, "asm"))
    for mode, env in (("recompilado", {}), ("intérprete", {"PSX_INTERP": "1"})):
        code, out = run(host, env)
        fails = [l.strip() for l in out.splitlines() if "FALLA" in l]
        check(f"asm_test {mode}", "resultado: 18/18" in out and code == 0, "; ".join(fails))

    print("GPU + GTE (cubo 3D):")
    exe = build_ps1("gpu_test", os.path.join(T, "gpu", "gpu_test.c"))
    host = recompile(exe, os.path.join(work, "gpu"))
    code, out = run(host, {"PSX_FRAMES": "60", "PSX_DUMP": os.path.join(work, "gpu", "f")})
    ppm = os.path.join(work, "gpu", "f_final.ppm")
    if os.path.exists(ppm):
        data = open(ppm, "rb").read()
        colors = len(set(data[i:i + 3] for i in range(15, len(data) - 3, 3 * 97)))
    else:
        colors = 0
    check("gpu_test renderiza", code == 0 and colors > 20, f"({colors} colores distintos)")

    print("Mando y memory card (SIO0):")
    exe = build_ps1("sio_test", os.path.join(T, "sio", "sio_test.c"))
    host = recompile(exe, os.path.join(work, "sio"))
    d = os.path.join(work, "sio")
    open(os.path.join(d, "controles.ini"), "w").write("[mando]\ncruz = A\narriba = DPAD_ARRIBA\n")
    code, out = run(host, {"PSX_BUTTONS": str((1 << 0) | (1 << 12)), "PSX_FRAMES": "200"}, cwd=d)
    check("mando mapeado", "pulsados: CRUZ ARRIBA" in out)
    check("memory card", "datos verificados OK" in out and os.path.getsize(os.path.join(d, "memcard1.mcd")) == 131072)

    print("Kernel HLE (IRQ con HookEntryInt, eventos, InitPad, memory card por la BIOS):")
    exe = build_ps1("irq_test", os.path.join(T, "irq", "irq_test.c"), os.path.join(T, "irq", "irq_asm.s"))
    d = os.path.join(work, "irq")
    host = recompile(exe, d)
    for mode, env in (("recompilado", {}), ("intérprete", {"PSX_INTERP": "1"})):
        code, out = run(host, dict(env, PSX_FRAMES="600"), cwd=d)
        m = re.search(r"resultado: (\d+)/(\d+)", out)
        good = code == 0 and m is not None and m.group(1) == m.group(2)
        check(f"irq_test {mode}", good,
              f"({m.group(0) if m else 'sin resultado'})" + ("" if good else "\n" + out[-600:]))

    print("CD-ROM (comandos, puerto de datos y DMA3):")
    exe = build_ps1("cd_test", os.path.join(T, "cd", "cd_test.c"))
    host = recompile(exe, os.path.join(work, "cd"))
    discs = os.path.join(work, "discos")
    subprocess.run([sys.executable, os.path.join(ROOT, "tests", "disc", "make_test_disc.py"), exe, discs],
                   check=True, capture_output=True)
    for img in ("prueba.bin", "prueba.iso"):
        code, out = run(host, {"PSX_DISC": os.path.join(discs, img), "PSX_FRAMES": "600"})
        check(f"cd_test con {img}", code == 0 and "pvd: 0 CD001" in out and "getid: SCEA" in out
              and "system.cnf encontrado" in out, "" if code == 0 else out[-300:])
finally:
    shutil.rmtree(work, ignore_errors=True)

print("\nRESULTADO:", "TODO OK" if ok_all else "HAY FALLAS")
sys.exit(0 if ok_all else 1)
