#!/usr/bin/env python3
"""Convierte un ELF MIPS en un ejecutable PS-X EXE."""
import struct, subprocess, sys, tempfile, os
elf, out = sys.argv[1], sys.argv[2]
with tempfile.TemporaryDirectory() as d:
    raw = os.path.join(d, "t.bin")
    subprocess.check_call(["llvm-objcopy", "-O", "binary", "--remove-section=.bss", elf, raw])
    body = open(raw, "rb").read()
syms = {}
for line in subprocess.check_output(["llvm-nm", elf], text=True).splitlines():
    p = line.split()
    if len(p) == 3: syms[p[2]] = int(p[0], 16)
body += b"\0" * ((-len(body)) % 2048)
hdr = bytearray(2048)
hdr[0:8] = b"PS-X EXE"
struct.pack_into("<IIII", hdr, 0x10, syms["_start"], syms["_gp"], syms["__text_start"], len(body))
struct.pack_into("<II", hdr, 0x28, syms["__bss_start"], syms["__bss_end"] - syms["__bss_start"])
struct.pack_into("<II", hdr, 0x30, 0x801FFF00, 0)
hdr[0x4C:0x4C+31] = b"Sony Computer Entertainment Inc"[:31]
open(out, "wb").write(bytes(hdr) + body)
print(f"{out}: {len(body)} bytes, entrada 0x{syms['_start']:08X}")
