"""Pruebas de lectura de discos con el formato REAL de cada tipo de imagen.

Uso: python tests/disc/test_disc_formats.py
Necesita pycdlib (pip install pycdlib). No necesita clang ni make.

Cubre: ISO 2048, BIN/CUE 2352 (con BOM, varias pistas y FILE separados),
MDF 2448 (con subcanal), ECM (formato de Neill Corlett: cabecera Mode 2
como literal + cuerpo Mode 2), PBP con disco > 38 MB y ZIP."""
import io
import os
import shutil
import struct
import sys
import tempfile
import zipfile
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, ROOT)
import pycdlib  # noqa: E402
from psx2xbox.core.disc import open_disc  # noqa: E402

SYNC = b"\x00" + b"\xFF" * 10 + b"\x00"
MARK = b"FIN-DEL-DISCO-" * 400
ok_all = True


def check(name, cond, detail=""):
    global ok_all
    print(f"  [{'OK' if cond else 'FALLA'}] {name} {detail}")
    ok_all &= bool(cond)


def make_exe() -> bytes:
    body = bytes(range(256)) * 16
    hdr = bytearray(2048)
    hdr[0:8] = b"PS-X EXE"
    struct.pack_into("<IIII", hdr, 0x10, 0x80010000, 0, 0x80010000, len(body))
    struct.pack_into("<II", hdr, 0x30, 0x801FFF00, 0)
    return bytes(hdr) + body


EXE = make_exe()


def make_iso(path: str):
    iso = pycdlib.PyCdlib()
    iso.new(interchange_level=1, sys_ident="PLAYSTATION", vol_ident="PRUEBA_DISCO", xa=True)
    cnf = b"BOOT=cdrom:\\SLUS_123.45;1\r\nTCB=4\r\nEVENT=10\r\n"
    iso.add_fp(io.BytesIO(cnf), len(cnf), "/SYSTEM.CNF;1")
    iso.add_fp(io.BytesIO(EXE), len(EXE), "/SLUS_123.45;1")
    iso.add_directory("/DATOS")
    big = b"\0" * (40 * 1024 * 1024)          # más de 16384 sectores (límite del bug del PBP)
    iso.add_fp(io.BytesIO(big), len(big), "/DATOS/RELLENO.BIN;1")
    iso.add_fp(io.BytesIO(MARK), len(MARK), "/DATOS/ZFINAL.DAT;1")
    iso.write(path)
    lba = iso.get_record(iso_path="/DATOS/ZFINAL.DAT;1").extent_location()
    iso.close()
    return lba


def bcd(v):
    return ((v // 10) << 4) | (v % 10)


def to_raw(data: bytes, sub_extra: int = 0) -> bytes:
    """ISO 2048 -> sectores Mode 2 Form 1 de 2352 (+ subcanal opcional)."""
    out = bytearray()
    for lba in range(len(data) // 2048):
        a = lba + 150
        hdr = SYNC + bytes([bcd(a // 4500), bcd((a // 75) % 60), bcd(a % 75), 2])
        sub = bytes([0, 0, 0x08, 0]) * 2
        out += hdr + sub + data[lba * 2048:(lba + 1) * 2048] + b"\0" * 280 + b"\0" * sub_extra
    return bytes(out)


def ecm_hdr(typ, num):
    num -= 1
    c = typ | ((num & 0x1F) << 2)
    num >>= 5
    out = bytearray([c | (0x80 if num else 0)])
    while num:
        c = num & 0x7F
        num >>= 7
        out.append(c | (0x80 if num else 0))
    return out


def to_ecm(raw: bytes) -> bytes:
    """Igual que el ecm original: sync + cabecera Mode 2 como literal (tipo 0,
    16 bytes) y luego el sector Mode 2 Form 1 (tipo 2: subencabezado + datos)."""
    out = bytearray(b"ECM\x00")
    for k in range(0, len(raw), 2352):
        s = raw[k:k + 2352]
        out += ecm_hdr(0, 16) + s[:16]
        out += ecm_hdr(2, 1) + s[0x14:0x18] + s[0x18:0x18 + 2048]
    out += bytes([0xFC, 0xFF, 0xFF, 0xFF, 0x3F]) + b"\0\0\0\0"
    return bytes(out)


def to_pbp(raw: bytes) -> bytes:
    blocks, table = bytearray(), bytearray()
    BLK = 0x9300
    for k in range(0, len(raw), BLK):
        chunk = raw[k:k + BLK].ljust(BLK, b"\0")
        comp = zlib.compressobj(9, zlib.DEFLATED, -15)
        c = comp.compress(chunk) + comp.flush()
        if len(c) >= BLK:
            c = chunk
        table += struct.pack("<II", len(blocks), len(c)) + b"\0" * 24
        blocks += c
    psar = bytearray(b"PSISOIMG0000".ljust(0x4000, b"\0")) + table
    psar = psar.ljust(0x100000, b"\0") + blocks
    hdr = b"\x00PBP" + struct.pack("<I", 0x10000) + struct.pack("<8I", *([0x28] * 8))
    return hdr + bytes(psar)


def verify(name, path):
    try:
        d = open_disc(path, log=lambda m: None)
        fin = d.find("/DATOS/ZFINAL.DAT")
        good = (d.game_id == "SLUS-12345" and d.boot_exe() == EXE and fin is not None
                and d.read_file(fin) == MARK)
        ss = d.sectors.sector_size if d.sectors else "-"
        check(name, good, f"(id {d.game_id}, {len(d.files)} entradas, sector {ss})")
        d.close()
    except Exception as e:  # el fallo se informa como prueba fallida
        check(name, False, f"-> {type(e).__name__}: {e}")


work = tempfile.mkdtemp(prefix="psx2xbox_disc_")
try:
    iso_path = os.path.join(work, "prueba.iso")
    lba = make_iso(iso_path)
    data = open(iso_path, "rb").read()
    print(f"Disco de prueba: {len(data) // 2048} sectores, ZFINAL.DAT en LBA {lba}")
    raw = to_raw(data)

    verify("ISO 2048", iso_path)

    open(os.path.join(work, "Juego (Track 1).bin"), "wb").write(raw)
    open(os.path.join(work, "Juego (Track 2).bin"), "wb").write(b"\0" * 2352 * 300)
    cue = ('\ufeffREM GENRE Prueba\r\nFILE "Juego (Track 1).bin" BINARY\r\n  TRACK 01 MODE2/2352\r\n'
           '    INDEX 01 00:00:00\r\nFILE "Juego (Track 2).bin" BINARY\r\n  TRACK 02 AUDIO\r\n'
           '    INDEX 00 00:00:00\r\n    INDEX 01 00:02:00\r\n')
    open(os.path.join(work, "Juego.cue"), "w", encoding="utf-8", newline="").write(cue)
    verify("CUE con BOM y varias pistas", os.path.join(work, "Juego.cue"))

    open(os.path.join(work, "prueba.bin"), "wb").write(raw)
    verify("BIN suelto 2352", os.path.join(work, "prueba.bin"))

    open(os.path.join(work, "sub.mdf"), "wb").write(to_raw(data, 96))
    verify("MDF 2448 (con subcanal)", os.path.join(work, "sub.mdf"))

    open(os.path.join(work, "prueba.ecm"), "wb").write(to_ecm(raw))
    verify("ECM (formato real)", os.path.join(work, "prueba.ecm"))

    open(os.path.join(work, "EBOOT.PBP"), "wb").write(to_pbp(raw))
    verify("PBP con disco > 38 MB", os.path.join(work, "EBOOT.PBP"))

    with zipfile.ZipFile(os.path.join(work, "prueba.zip"), "w", zipfile.ZIP_DEFLATED) as z:
        z.write(os.path.join(work, "prueba.bin"), "prueba.bin")
        z.writestr("prueba.cue", 'FILE "prueba.bin" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n')
    verify("ZIP con BIN/CUE", os.path.join(work, "prueba.zip"))
finally:
    shutil.rmtree(work, ignore_errors=True)

print("\nRESULTADO:", "TODO OK" if ok_all else "HAY FALLAS")
sys.exit(0 if ok_all else 1)

