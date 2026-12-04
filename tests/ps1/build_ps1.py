"""Compila programas de prueba de PS1 sin bash, make ni llvm-objcopy.

Usa clang del sistema si existe; si no, el clang que trae el paquete
`ziglang` de pip (python -m pip install ziglang). Funciona en Windows y Linux.

  python tests/ps1/build_ps1.py <salida_sin_extension> <fuentes .c/.s...>
"""
from __future__ import annotations
import os
import shutil
import struct
import subprocess
import sys
import tempfile

SDK = os.path.join(os.path.dirname(os.path.abspath(__file__)), "sdk")
CFLAGS = ["-mabi=32", "-msoft-float", "-mno-abicalls", "-fno-pic", "-O2", "-fno-builtin",
          "-ffreestanding", "-w", "-mno-check-zero-division"]   # sin TEQ (no existe en el R3000A)


def _zig() -> list[str] | None:
    try:
        import ziglang  # noqa: F401
        return [sys.executable, "-m", "ziglang"]
    except ImportError:
        return None


def mips_cc() -> list[str]:
    if shutil.which("clang") and shutil.which("ld.lld"):
        # -G0: sin "small data" relativa a $gp (con .data grande queda fuera de los ±32 KB de _gp)
        return ["clang", "-target", "mipsel-none-elf", "-march=mips1", "-G0"]
    z = _zig()
    if z:
        return z + ["cc", "-target", "mipsel-freestanding-none", "-mcpu=mips1"]
    raise RuntimeError("No hay clang con soporte MIPS: instala LLVM o 'pip install ziglang'")


def mips_ld() -> list[str]:
    lld = shutil.which("ld.lld")
    if lld:
        return [lld]   # ruta completa: en Windows "ld.lld" no recibe ".exe" automáticamente
    return _zig() + ["ld.lld"]


def host_cc() -> list[str]:
    for c in ("gcc", "clang", "cc"):
        if shutil.which(c):
            return [c]
    z = _zig()
    if z:
        return z + ["cc"]
    raise RuntimeError("No hay compilador de C para el PC: instala gcc/clang o 'pip install ziglang'")


def elf_to_psexe(elf_path: str, out_path: str):
    """Convierte el ELF enlazado con ps1.ld en un PS-X EXE."""
    d = open(elf_path, "rb").read()
    if d[:4] != b"\x7fELF":
        raise RuntimeError("ELF inválido")
    e_phoff, e_shoff = struct.unpack_from("<II", d, 0x1C)
    e_phentsize, e_phnum, e_shentsize, e_shnum = struct.unpack_from("<HHHH", d, 0x2A)
    # símbolos
    syms = {}
    secs = [struct.unpack_from("<IIIIIIIIII", d, e_shoff + k * e_shentsize) for k in range(e_shnum)]
    for s in secs:
        if s[1] == 2:   # SHT_SYMTAB
            strtab = secs[s[6]]
            for k in range(s[5] // 16):
                name, value = struct.unpack_from("<II", d, s[4] + k * 16)
                end = d.index(b"\0", strtab[4] + name)
                syms[d[strtab[4] + name:end].decode()] = value
    base = syms["__text_start"]
    body = bytearray()
    for k in range(e_phnum):
        p_type, p_off, p_vaddr, _, p_filesz = struct.unpack_from("<IIIII", d, e_phoff + k * e_phentsize)
        if p_type == 1 and p_filesz:
            pos = p_vaddr - base
            if len(body) < pos + p_filesz:
                body += b"\0" * (pos + p_filesz - len(body))
            body[pos:pos + p_filesz] = d[p_off:p_off + p_filesz]
    body += b"\0" * ((-len(body)) % 2048)
    hdr = bytearray(2048)
    hdr[0:8] = b"PS-X EXE"
    struct.pack_into("<IIII", hdr, 0x10, syms["_start"], syms["_gp"], base, len(body))
    struct.pack_into("<II", hdr, 0x28, syms["__bss_start"], syms["__bss_end"] - syms["__bss_start"])
    struct.pack_into("<II", hdr, 0x30, 0x801FFF00, 0)
    hdr[0x4C:0x4C + 31] = b"Sony Computer Entertainment Inc"
    open(out_path, "wb").write(bytes(hdr) + bytes(body))


def build(out: str, srcs: list[str]) -> str:
    cc = mips_cc()
    with tempfile.TemporaryDirectory() as tmp:
        objs = []
        for n, s in enumerate([os.path.join(SDK, "crt0.s"), os.path.join(SDK, "bios.s")] + list(srcs)):
            o = os.path.join(tmp, f"{n}.o")
            p = subprocess.run(cc + CFLAGS + ["-c", s, "-o", o], capture_output=True, text=True)
            if p.returncode:
                raise RuntimeError(f"Error compilando {s}:\n{p.stderr[-3000:]}")
            objs.append(o)
        elf = os.path.join(tmp, "out.elf")
        p = subprocess.run(mips_ld() + ["-m", "elf32ltsmip", "-T", os.path.join(SDK, "ps1.ld"), "-o", elf] + objs,
                           capture_output=True, text=True)
        if p.returncode:
            raise RuntimeError(f"Error enlazando:\n{p.stderr[-3000:]}")
        elf_to_psexe(elf, out + ".exe")
    return out + ".exe"


if __name__ == "__main__":
    print(build(sys.argv[1], sys.argv[2:]))
