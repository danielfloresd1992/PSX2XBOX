"""Lectura de ejecutables PS-X EXE (formato de los ejecutables de PlayStation)."""
from __future__ import annotations
import struct
from dataclasses import dataclass


class PsxExeError(Exception):
    pass


@dataclass
class PsxExe:
    pc: int          # punto de entrada
    gp: int          # valor inicial de $gp
    text_addr: int   # dirección donde se carga el código/datos
    text_size: int
    bss_addr: int
    bss_size: int
    sp_base: int     # base de la pila (0 = usar la por defecto)
    sp_size: int
    region: str      # texto de región del encabezado ("Sony Computer Entertainment Inc. for ...")
    body: bytes      # contenido que se copia a text_addr

    @property
    def end_addr(self) -> int:
        return self.text_addr + len(self.body)

    @property
    def initial_sp(self) -> int:
        if self.sp_base:
            return (self.sp_base + self.sp_size) & 0xFFFFFFFF
        return 0x801FFF00

    def word(self, addr: int) -> int | None:
        off = addr - self.text_addr
        if off < 0 or off + 4 > len(self.body) or (addr & 3):
            return None
        return struct.unpack_from("<I", self.body, off)[0]

    def contains(self, addr: int) -> bool:
        return self.text_addr <= addr < self.end_addr


def parse_exe(data: bytes) -> PsxExe:
    if len(data) < 0x800 or data[:8] != b"PS-X EXE":
        raise PsxExeError("No es un ejecutable PS-X EXE válido")
    pc, gp, taddr, tsize = struct.unpack_from("<IIII", data, 0x10)
    baddr, bsize = struct.unpack_from("<II", data, 0x28)
    spb, sps = struct.unpack_from("<II", data, 0x30)
    region = data[0x4C:0x800].split(b"\0", 1)[0].decode("latin-1", "replace").strip()
    body = data[0x800:0x800 + tsize]
    if len(body) < tsize:
        body = body + b"\0" * (tsize - len(body))
    if not (0x80000000 <= taddr < 0x80200000 or 0x00000000 <= taddr < 0x00200000 or 0xA0000000 <= taddr < 0xA0200000):
        raise PsxExeError(f"Dirección de carga fuera de la RAM: 0x{taddr:08X}")
    if tsize > 0x200000:
        raise PsxExeError(f"Tamaño de código excesivo: {tsize} bytes")
    return PsxExe(pc, gp, taddr, tsize, baddr, bsize, spb, sps, region, body)
