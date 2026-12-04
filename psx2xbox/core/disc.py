"""Lectura de discos de PlayStation en todos los formatos habituales.

Formatos: CUE/BIN (multipista), BIN/IMG/MDF sueltos, ISO, CCD/IMG, ECM, PBP
(eboot de PSN), CHD (vía chdman), ZIP con cualquiera de los anteriores y
ejecutables PS-X EXE sueltos. Detecta sectores de 2048 / 2336 / 2352 bytes.
"""
from __future__ import annotations
import os
import re
import shutil
import struct
import subprocess
import tempfile
import zipfile
import zlib
from dataclasses import dataclass, field

SYNC = b"\x00" + b"\xFF" * 10 + b"\x00"
DISC_EXTS = (".cue", ".bin", ".img", ".iso", ".mdf", ".mds", ".ccd", ".ecm", ".pbp", ".chd", ".zip", ".exe", ".psx", ".ps-x")


class DiscError(Exception):
    pass


@dataclass
class IsoFile:
    path: str          # ruta completa dentro del disco, p. ej. "/DATA/TEX.TIM"
    lba: int
    size: int
    is_dir: bool = False
    xa: bool = False   # archivo con sectores Mode 2 Form 2 (XA/STR)


SECTOR_SIZES = (2048, 2336, 2352, 2448)   # 2448 = 2352 + 96 bytes de subcanal (MDF/IMG/CCD)


class SectorSource:
    """Acceso a sectores de una imagen. sector_size: 2048, 2336, 2352 o 2448."""

    def __init__(self, path: str, sector_size: int, offset: int = 0):
        self.path = path
        self.f = open(path, "rb")
        self.sector_size = sector_size
        self.offset = offset
        self.f.seek(0, 2)
        self.count = (self.f.tell() - offset) // sector_size

    def raw(self, lba: int) -> bytes:
        self.f.seek(self.offset + lba * self.sector_size)
        return self.f.read(self.sector_size)

    def user_data(self, lba: int) -> bytes:
        """Los 2048 bytes de datos de usuario (Mode 1 o Mode 2 Form 1)."""
        s = self.raw(lba)
        if self.sector_size == 2048:
            return s
        if self.sector_size == 2336:
            return s[8:8 + 2048]
        mode = s[15] if len(s) > 15 else 2
        return s[16:16 + 2048] if mode == 1 else s[24:24 + 2048]

    def raw2352(self, lba: int) -> bytes:
        """Sector completo de 2352 bytes (sin subcanal); se reconstruye si la imagen es de 2048/2336."""
        s = self.raw(lba)
        if self.sector_size == 2352:
            return s
        if self.sector_size == 2448:
            return s[:2352]
        a = lba + 150
        bcd = lambda v: ((v // 10) << 4) | (v % 10)
        hdr = SYNC + bytes([bcd(a // 4500), bcd((a // 75) % 60), bcd(a % 75), 2])
        if self.sector_size == 2336:
            return (hdr + s).ljust(2352, b"\0")
        return hdr + b"\0\0\x08\0\0\0\x08\0" + s.ljust(2048, b"\0") + b"\0" * 280

    def subheader(self, lba: int) -> bytes | None:
        s = self.raw(lba)
        if self.sector_size in (2352, 2448):
            return s[16:24]
        if self.sector_size == 2336:
            return s[0:8]
        return None

    def close(self):
        self.f.close()


def detect_sector_size(path: str) -> int:
    """Detecta el tamaño de sector buscando el descriptor ISO 9660 (sector 16)
    con cada tamaño posible; si no aparece, usa el patrón de sincronismo."""
    with open(path, "rb") as f:
        head = f.read(2448 * 18)
        f.seek(0, 2)
        size = f.tell()
    # posición de "CD001" dentro del sector 16 (Mode 2 Form 1 / Mode 1)
    pvd_pos = {2352: (25, 17), 2448: (25, 17), 2048: (1,), 2336: (9, 1)}
    for ss in (2352, 2448, 2048, 2336):
        for off in pvd_pos[ss]:
            p = 16 * ss + off
            if head[p:p + 5] == b"CD001":
                return ss
    if head[:12] == SYNC:
        if head[2448:2448 + 12] == SYNC and head[2352:2352 + 12] != SYNC:
            return 2448
        return 2352
    for ss in (2352, 2448, 2336):
        if size % ss == 0 and size % 2048 != 0:
            return ss
    return 2048


# ----------------------------------------------------------------- CUE
def parse_cue(path: str) -> tuple[str, int]:
    """Devuelve (archivo de la pista de datos, tamaño de sector)."""
    base = os.path.dirname(os.path.abspath(path))
    raw = open(path, "rb").read()
    for enc in ("utf-8-sig", "cp1252", "latin-1"):   # .cue en UTF-8 (con o sin BOM) o ANSI
        try:
            text = raw.decode(enc)
            break
        except UnicodeDecodeError:
            continue
    current_file = None
    for line in text.splitlines():
        line = line.strip().lstrip("\ufeff")
        m = re.match(r'FILE\s+(?:"(.+)"|(\S+))\s+(BINARY|MOTOROLA|WAVE|MP3|AIFF)\s*$', line, re.I)
        if m:
            current_file = (m.group(1) or m.group(2)).replace("\\", os.sep).replace("/", os.sep)
            continue
        m = re.match(r"TRACK\s+(\d+)\s+(\S+)", line, re.I)
        if m and current_file:
            mode = m.group(2).upper()
            if mode.startswith(("MODE", "CDI")):
                size = int(mode.split("/")[1]) if "/" in mode else 2352
                return _resolve_track_file(base, current_file), size
    raise DiscError("El archivo .cue no tiene pista de datos")


def _resolve_track_file(base: str, name: str) -> str:
    """Busca el archivo de la pista: ruta exacta, sin distinguir mayúsculas,
    solo el nombre (si el .cue trae una ruta absoluta de otro PC) o comprimido .ecm."""
    cands = [os.path.join(base, name), os.path.join(base, os.path.basename(name))]
    for c in cands:
        if os.path.exists(c):
            return c
    want = os.path.basename(name).lower()
    for cand in os.listdir(base):
        if cand.lower() in (want, want + ".ecm"):
            return os.path.join(base, cand)
    return cands[0]


# ----------------------------------------------------------------- ECM
def decode_ecm(src: str, dst: str, progress=None):
    """Decodifica una imagen .ecm (formato de Neill Corlett, el de unecm) a .bin.

    Tipos de bloque:
      0 = bytes literales (incluye el sync + cabecera de los sectores Mode 2)
      1 = sector Mode 1: dirección (3) + datos (2048)          -> 2352 bytes
      2 = Mode 2 Form 1: subencabezado (4) + datos (2048)      -> 2336 bytes
      3 = Mode 2 Form 2: subencabezado (4) + datos (2324)      -> 2336 bytes
    En los tipos 2 y 3 el sync y la cabecera NO se escriben: ya vienen como
    literal (tipo 0) justo antes. ECC/EDC se dejan en cero (no hacen falta
    para leer los datos)."""
    def need(n: int) -> bytes:
        b = fi.read(n)
        if len(b) != n:
            raise DiscError("El archivo ECM está incompleto o dañado")
        return b

    with open(src, "rb") as fi, open(dst, "wb") as fo:
        if fi.read(4) != b"ECM\x00":
            raise DiscError("Encabezado ECM inválido")
        total = os.path.getsize(src) or 1
        blocks = 0
        while True:
            c = fi.read(1)
            if not c:
                raise DiscError("El archivo ECM no tiene marca de fin (¿descarga incompleta?)")
            c = c[0]
            typ = c & 3
            num = (c >> 2) & 0x1F
            bits = 5
            while c & 0x80:
                c = need(1)[0]
                num |= (c & 0x7F) << bits
                bits += 7
            num &= 0xFFFFFFFF
            if num == 0xFFFFFFFF:
                break                      # fin (seguido del EDC total, que no se verifica)
            num += 1
            if typ == 0:
                while num:
                    k = min(num, 1 << 20)
                    fo.write(need(k))
                    num -= k
            else:
                for _ in range(num):
                    if typ == 1:
                        addr = need(3)
                        fo.write(SYNC + addr + b"\x01" + need(2048) + b"\0" * 288)
                    elif typ == 2:
                        sh = need(4)
                        fo.write(sh + sh + need(2048) + b"\0" * 280)
                    else:
                        sh = need(4)
                        fo.write(sh + sh + need(2324) + b"\0" * 4)
            blocks += 1
            if progress and blocks % 256 == 0:
                progress(fi.tell() / total)
        if progress:
            progress(1.0)


# ----------------------------------------------------------------- PBP
def decode_pbp(src: str, dst: str, progress=None):
    """Extrae el disco (el primero, si hay varios) de un EBOOT.PBP de PS1."""
    with open(src, "rb") as f:
        hdr = f.read(0x28)
        if hdr[:4] != b"\x00PBP":
            raise DiscError("No es un archivo PBP")
        psar = struct.unpack_from("<I", hdr, 0x24)[0]
        f.seek(psar)
        magic = f.read(16)
        if magic.startswith(b"PSTITLEIMG"):
            f.seek(psar + 0x200)
            first = struct.unpack("<I", f.read(4))[0]
            if not first:
                raise DiscError("PBP multidisco sin discos")
            psar += first
            f.seek(psar)
            magic = f.read(16)
        if not magic.startswith(b"PSISOIMG"):
            raise DiscError("PBP sin imagen de PS1 (¿es un juego de PSP?)")
        # tabla de bloques: de psar+0x4000 hasta psar+0x100000 (hasta 31232 bloques
        # de 16 sectores = discos de ~1,1 GB). Antes solo se leían 1024 bloques
        # (38 MB) y los juegos más grandes quedaban cortados.
        f.seek(psar + 0x4000)
        table = f.read(0x100000 - 0x4000)
        entries = []
        for k in range(0, len(table) - 31, 32):
            off, length = struct.unpack_from("<II", table, k)
            if length == 0:
                break
            entries.append((off, length))
        if not entries:
            raise DiscError("El PBP no tiene tabla de bloques (¿archivo dañado?)")
        with open(dst, "wb") as fo:
            for n, (off, length) in enumerate(entries):
                f.seek(psar + 0x100000 + off)
                blk = f.read(length)
                if length < 0x9300:
                    try:
                        blk = zlib.decompressobj(-15).decompress(blk)
                    except zlib.error:
                        raise DiscError("Bloque del PBP con compresión no reconocida. Los EBOOT oficiales "
                                        "de PSN están cifrados: conviértelo antes a BIN/CUE con PSXPackager.")
                fo.write(blk)
                if progress and n % 64 == 0:
                    progress(n / max(1, len(entries)))


# ----------------------------------------------------------------- Disco
@dataclass
class Disc:
    source_path: str
    image_path: str = ""
    sectors: SectorSource | None = None
    files: list = field(default_factory=list)
    exe_only: bytes | None = None   # cuando se abre un .exe suelto
    temp_dir: str | None = None
    volume_id: str = ""
    boot_path: str = ""
    game_id: str = ""
    system_cnf: str = ""

    # ----- ISO 9660
    def _parse_dir(self, lba: int, size: int, prefix: str, depth: int = 0):
        if depth > 12:
            return
        data = b""
        for k in range((size + 2047) // 2048):
            data += self.sectors.user_data(lba + k)
        pos = 0
        while pos < len(data):
            ln = data[pos]
            if ln == 0:
                pos = (pos // 2048 + 1) * 2048
                continue
            rec = data[pos:pos + ln]
            pos += ln
            if len(rec) < 34:
                continue
            ext = struct.unpack_from("<I", rec, 2)[0]
            sz = struct.unpack_from("<I", rec, 10)[0]
            flags = rec[25]
            nlen = rec[32]
            name = rec[33:33 + nlen]
            if name in (b"\x00", b"\x01"):
                continue
            name = name.decode("latin-1").split(";")[0]
            # extensión XA del registro: atributos de Form 2 / interleave
            su = rec[33 + nlen + (1 - nlen % 2):]
            xa = False
            if len(su) >= 14 and su[6:8] == b"XA":
                attr = struct.unpack_from(">H", su, 4)[0]
                xa = bool(attr & 0x3000)
            path = f"{prefix}/{name}"
            if flags & 2:
                self.files.append(IsoFile(path, ext, sz, True))
                self._parse_dir(ext, sz, path, depth + 1)
            else:
                self.files.append(IsoFile(path, ext, sz, False, xa))

    def read_file(self, f: IsoFile) -> bytes:
        out = bytearray()
        for k in range((f.size + 2047) // 2048):
            out += self.sectors.user_data(f.lba + k)
        return bytes(out[:f.size])

    def find(self, path: str) -> IsoFile | None:
        p = "/" + path.strip("/\\").replace("\\", "/").upper()
        for f in self.files:
            if f.path.upper() == p:
                return f
        return None

    def export_raw_image(self, dst: str, progress=None, cancel=lambda: False) -> int:
        """Escribe la pista de datos como imagen de 2352 bytes por sector (formato que
        lee el CD-ROM del runtime en el Xbox). Devuelve el número de sectores."""
        if self.sectors is None:
            raise DiscError("Juego cargado como ejecutable suelto: no hay disco que copiar")
        n = self.sectors.count
        with open(dst, "wb") as fo:
            if self.sectors.sector_size == 2352:
                self.sectors.f.seek(self.sectors.offset)
                left = n * 2352
                while left:
                    if cancel():
                        raise RuntimeError("Cancelado")
                    blk = self.sectors.f.read(min(left, 2352 * 512))
                    if not blk:
                        break
                    fo.write(blk)
                    left -= len(blk)
                    if progress:
                        progress(1 - left / max(1, n * 2352))
            else:
                for lba in range(n):
                    if cancel():
                        raise RuntimeError("Cancelado")
                    fo.write(self.sectors.raw2352(lba))
                    if progress and lba % 2048 == 0:
                        progress(lba / max(1, n))
        return n

    def boot_exe(self) -> bytes:
        if self.exe_only is not None:
            return self.exe_only
        if not self.boot_path:
            raise DiscError("No se encontró el ejecutable de arranque (SYSTEM.CNF / PSX.EXE)")
        f = self.find(self.boot_path)
        if f is None:
            raise DiscError(f"El disco menciona {self.boot_path} pero no existe")
        return self.read_file(f)

    def close(self):
        if self.sectors:
            self.sectors.close()
        if self.temp_dir and os.path.isdir(self.temp_dir):
            shutil.rmtree(self.temp_dir, ignore_errors=True)


def _game_id_from_boot(boot: str) -> str:
    name = os.path.basename(boot.replace("\\", "/")).upper()
    m = re.match(r"([A-Z]{4})[_-](\d{3})\.?(\d{2})", name)
    if m:
        return f"{m.group(1)}-{m.group(2)}{m.group(3)}"
    return os.path.splitext(name)[0] or "PSX"


def open_disc(path: str, progress=None, log=print) -> Disc:
    """Abre cualquier formato soportado y devuelve un Disc listo para leer."""
    ext = os.path.splitext(path)[1].lower()
    disc = Disc(source_path=path)
    image = path

    if ext == ".zip":
        tmp = tempfile.mkdtemp(prefix="psx2xbox_")
        disc.temp_dir = tmp
        with zipfile.ZipFile(path) as z:
            names = [n for n in z.namelist() if os.path.splitext(n)[1].lower() in DISC_EXTS and not n.endswith("/")]
            if not names:
                raise DiscError("El ZIP no contiene ninguna imagen de disco reconocida")
            log("Descomprimiendo ZIP…")
            z.extractall(tmp)
        pref = sorted(names, key=lambda n: [".cue", ".ccd", ".pbp", ".chd", ".ecm", ".bin", ".img", ".iso", ".mdf", ".exe"].index(os.path.splitext(n)[1].lower()) if os.path.splitext(n)[1].lower() in [".cue", ".ccd", ".pbp", ".chd", ".ecm", ".bin", ".img", ".iso", ".mdf", ".exe"] else 99)
        inner = open_disc(os.path.join(tmp, pref[0]), progress, log)
        inner.source_path = path
        inner.temp_dir = tmp
        return inner

    if ext in (".exe", ".psx", ".ps-x"):
        data = open(path, "rb").read()
        if data[:8] != b"PS-X EXE":
            raise DiscError("El archivo no es un ejecutable PS-X EXE")
        disc.exe_only = data
        disc.game_id = os.path.splitext(os.path.basename(path))[0].upper()[:16]
        disc.boot_path = os.path.basename(path)
        disc.volume_id = disc.game_id
        return disc

    sector_size = None
    if ext == ".cue":
        image, sector_size = parse_cue(path)
        if image.lower().endswith(".ecm") and os.path.exists(image):
            path, ext = image, ".ecm"       # el .cue apunta a un .bin.ecm
    elif ext in (".ccd", ".mds"):
        stem = os.path.splitext(path)[0]
        image = next((stem + e for e in (".img", ".mdf", ".bin", ".IMG", ".MDF", ".BIN")
                      if os.path.exists(stem + e)), stem + (".img" if ext == ".ccd" else ".mdf"))
    if ext == ".ecm":
        tmp = tempfile.mkdtemp(prefix="psx2xbox_")
        disc.temp_dir = tmp
        image = os.path.join(tmp, "disco.bin")
        log("Decodificando ECM…")
        decode_ecm(path, image, progress)
        sector_size = 2352
    elif ext == ".pbp":
        tmp = tempfile.mkdtemp(prefix="psx2xbox_")
        disc.temp_dir = tmp
        image = os.path.join(tmp, "disco.bin")
        log("Extrayendo disco del PBP…")
        decode_pbp(path, image, progress)
        sector_size = 2352
    elif ext == ".chd":
        chdman = shutil.which("chdman")
        if not chdman:
            raise DiscError("Para abrir .chd hace falta 'chdman' (paquete mame-tools)")
        tmp = tempfile.mkdtemp(prefix="psx2xbox_")
        disc.temp_dir = tmp
        log("Convirtiendo CHD con chdman…")
        subprocess.run([chdman, "extractcd", "-i", path, "-o", os.path.join(tmp, "disco.cue"),
                        "-ob", os.path.join(tmp, "disco.bin")], check=True, capture_output=True)
        image, sector_size = parse_cue(os.path.join(tmp, "disco.cue"))

    if not os.path.exists(image):
        raise DiscError(f"No se encuentra la imagen de datos: {image}")
    # el tamaño real se detecta siempre (los .cue a veces declaran uno incorrecto)
    det = detect_sector_size(image)
    if sector_size not in SECTOR_SIZES or det != sector_size:
        sector_size = det
    disc.image_path = image
    disc.sectors = SectorSource(image, sector_size)

    pvd = disc.sectors.user_data(16)
    if pvd[1:6] != b"CD001":
        # último intento: probar todos los tamaños de sector
        for ss in SECTOR_SIZES:
            disc.sectors.close()
            disc.sectors = SectorSource(image, ss)
            pvd = disc.sectors.user_data(16)
            if pvd[1:6] == b"CD001":
                sector_size = ss
                break
        else:
            raise DiscError("No se encontró un sistema de archivos ISO 9660 (¿disco de audio, "
                            "imagen dañada o el .cue apunta al archivo equivocado?)")
    disc.volume_id = pvd[40:72].decode("latin-1").strip()
    root = pvd[156:156 + 34]
    disc._parse_dir(struct.unpack_from("<I", root, 2)[0], struct.unpack_from("<I", root, 10)[0], "")

    cnf = disc.find("SYSTEM.CNF")
    if cnf:
        text = disc.read_file(cnf).decode("latin-1", "replace")
        disc.system_cnf = text
        m = re.search(r"BOOT\s*=\s*cdrom:?\\?\\?([^\s;]+)", text, re.I)
        if m:
            disc.boot_path = m.group(1).replace("\\", "/").lstrip("/")
    if not disc.boot_path and disc.find("PSX.EXE"):
        disc.boot_path = "PSX.EXE"
    disc.game_id = _game_id_from_boot(disc.boot_path) if disc.boot_path else (disc.volume_id or "PSX")
    log(f"Disco abierto: {disc.volume_id or '(sin nombre)'} — {len([f for f in disc.files if not f.is_dir])} archivos, "
        f"sectores de {sector_size} bytes, arranque: {disc.boot_path or '?'}")
    return disc


REGIONS = {
    "SLUS": "NTSC-U (América)", "SCUS": "NTSC-U (América)", "SLES": "PAL (Europa)", "SCES": "PAL (Europa)",
    "SLPS": "NTSC-J (Japón)", "SCPS": "NTSC-J (Japón)", "SLPM": "NTSC-J (Japón)", "SIPS": "NTSC-J (Japón)",
    "SCED": "PAL (demo)", "SLED": "PAL (demo)", "PAPX": "NTSC-J (demo)", "SCAJ": "NTSC-J (Asia)",
}


def region_of(game_id: str) -> str:
    return REGIONS.get(game_id[:4].upper(), "Desconocida (se trata igual: sin bloqueo de región)")
