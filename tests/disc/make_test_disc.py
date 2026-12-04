"""Genera un disco de prueba de PS1 (homebrew propio) en todos los formatos
soportados: BIN/CUE (2352, con sectores XA de audio), ISO (2048), ECM, PBP y ZIP.
Contiene SYSTEM.CNF, el ejecutable de prueba, una textura TIM, un sonido VAG,
un VAB, un SEQ y un archivo de audio XA."""
import io, math, os, struct, sys, zipfile, zlib
import pycdlib

OUT = sys.argv[2] if len(sys.argv) > 2 else os.path.dirname(os.path.abspath(__file__)) + "/out"
EXE = sys.argv[1]
os.makedirs(OUT, exist_ok=True)


def encode_adpcm(samples):
    """Codificador ADPCM de SPU muy simple (filtro 0)."""
    out = bytearray()
    for k in range(0, len(samples), 28):
        blk = samples[k:k + 28] + [0] * (28 - len(samples[k:k + 28]))
        peak = max(1, max(abs(s) for s in blk))
        shift = 12
        while shift > 0 and (peak >> (12 - shift + 0)) > 7 * 2 ** (12 - shift) // 2 ** (12 - shift):
            break
        # elegir shift para que peak >> (12-shift) quepa en 4 bits con signo
        shift = 12
        while shift > 0 and (peak >> (12 - shift)) > 7:
            shift -= 1
        nibs = [max(-8, min(7, s >> (12 - shift))) & 15 for s in blk]
        flags = 1 if k + 28 >= len(samples) else 0
        out += bytes([shift & 15, flags]) + bytes(nibs[i] | (nibs[i + 1] << 4) for i in range(0, 28, 2))
    return bytes(out)


def sine(n, freq, rate, amp=12000):
    return [int(amp * math.sin(2 * math.pi * freq * i / rate)) for i in range(n)]


def make_tim():
    # 4 bits, 32x32, degradado con CLUT de 16 colores
    clut = [((i * 2) | ((31 - i * 2) << 5) | ((i) << 10)) & 0x7FFF for i in range(16)]
    clut[0] = 0
    w, h = 32, 32
    px = bytearray()
    for y in range(h):
        for x in range(0, w, 2):
            a = ((x // 4) + (y // 4)) % 16
            b = ((x // 4) + (y // 4) + 1) % 16
            px.append(a | (b << 4))
    clut_blk = struct.pack("<IHHHH", 12 + 32, 0, 480, 16, 1) + struct.pack("<16H", *clut)
    img_blk = struct.pack("<IHHHH", 12 + len(px), 640, 0, w // 4, h) + px
    return struct.pack("<II", 0x10, 0x08) + clut_blk + img_blk


def make_vag():
    body = encode_adpcm(sine(22050 // 2, 440, 22050))
    hdr = b"VAGp" + struct.pack(">IIII", 3, 0, len(body), 22050) + b"\0" * 12 + b"PRUEBA\0\0\0\0\0\0\0\0\0\0"
    return hdr + body


def make_vab():
    vags = [encode_adpcm(sine(4000, f, 22050)) for f in (262, 330, 392)]
    ps, ts, vs = 1, 1, len(vags)
    hdr = b"pBAV" + struct.pack("<IIIHHHHBBBBI", 7, 0, 0, 0, ps, ts, vs, 127, 64, 0, 0, 0)
    hdr = hdr[:0x20].ljust(0x20, b"\0")
    progs = b"\0" * (128 * 16)
    tones = b"\0" * (ps * 16 * 32)
    sizes = [0] + [len(v) // 8 for v in vags] + [0] * (255 - len(vags))
    table = struct.pack("<256H", *sizes)
    return hdr + progs + tones + table + b"".join(vags)


def make_seq():
    ev = bytes([0x00, 0x90, 60, 100, 0x60, 0x80, 60, 0, 0x00, 0xFF, 0x2F, 0x00])
    return b"pQES" + struct.pack(">I", 1) + struct.pack(">H", 480) + (500000).to_bytes(3, "big") + b"\x04\x02" + ev


# ------------------------------------------------------------ ISO 2048
exe = open(EXE, "rb").read()
iso = pycdlib.PyCdlib()
iso.new(interchange_level=1, sys_ident="PLAYSTATION", vol_ident="PSX2XBOX_PRUEBA", xa=True)
cnf = b"BOOT = cdrom:\\SLUS_000.01;1\r\nTCB = 4\r\nEVENT = 10\r\nSTACK = 801FFFF0\r\n"
for name, data in [("/SYSTEM.CNF;1", cnf), ("/SLUS_000.01;1", exe)]:
    iso.add_fp(io.BytesIO(data), len(data), name)
iso.add_directory("/DATOS")
for name, data in [("/DATOS/TEXTURA.TIM;1", make_tim()), ("/DATOS/SONIDO.VAG;1", make_vag()),
                   ("/DATOS/BANCO.VAB;1", make_vab()), ("/DATOS/MUSICA.SEQ;1", make_seq())]:
    iso.add_fp(io.BytesIO(data), len(data), name)
# archivo XA: 8 sectores reservados (se rellenan como Form 2 en el BIN)
XA_SECTORS = 8
iso.add_fp(io.BytesIO(b"\0" * 2048 * XA_SECTORS), 2048 * XA_SECTORS, "/DATOS/VOCES.XA;1")
iso_path = os.path.join(OUT, "prueba.iso")
iso.write(iso_path)
xa_rec = iso.get_record(iso_path="/DATOS/VOCES.XA;1")
xa_lba = xa_rec.extent_location()
iso.close()

# ------------------------------------------------------------ BIN 2352
def xa_payload(chan_phase):
    data = bytearray()
    smp = sine(28 * 8 * 18, 300, 37800, 9000)
    pos = 0
    for g in range(18):
        params = bytes([0x08] * 8)   # shift = 12 - 8 = 4, filtro 0
        hdr = params[:4] + params + params[4:]
        units = []
        for u in range(8):
            units.append([max(-8, min(7, smp[pos + j] >> 8)) & 15 for j in range(28)])
            pos += 28
        body = bytearray(112)
        for j in range(28):
            for u in range(0, 8, 2):
                body[j * 4 + u // 2] = units[u][j] | (units[u + 1][j] << 4)
        data += hdr + body
    return bytes(data) + b"\0" * 20


raw = bytearray()
with open(iso_path, "rb") as fi:
    data = fi.read()
nsect = len(data) // 2048
SYNC = b"\x00" + b"\xFF" * 10 + b"\x00"
for lba in range(nsect):
    m, s, f = (lba + 150) // 4500, ((lba + 150) // 75) % 60, (lba + 150) % 75
    bcd = lambda v: ((v // 10) << 4) | (v % 10)
    hdr = SYNC + bytes([bcd(m), bcd(s), bcd(f), 2])
    if xa_lba <= lba < xa_lba + XA_SECTORS:
        sub = bytes([1, 1, 0x64, 0x00]) * 2      # archivo 1, canal 1, audio+form2+tiempo real, mono 37.8 kHz 4 bits
        raw += hdr + sub + xa_payload(lba) + b"\0" * 4
    else:
        sub = bytes([0, 0, 0x08, 0]) * 2
        raw += hdr + sub + data[lba * 2048:(lba + 1) * 2048] + b"\0" * 280
bin_path = os.path.join(OUT, "prueba.bin")
open(bin_path, "wb").write(raw)
open(os.path.join(OUT, "prueba.cue"), "w").write('FILE "prueba.bin" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n')

# ------------------------------------------------------------ ECM
ecm = bytearray(b"ECM\x00")
def ecm_hdr(typ, num):
    num -= 1
    out = bytearray()
    c = typ | ((num & 0x1F) << 2)
    num >>= 5
    if num:
        c |= 0x80
    out.append(c)
    while num:
        c = num & 0x7F
        num >>= 7
        if num:
            c |= 0x80
        out.append(c)
    return out
for lba in range(nsect):
    sect = raw[lba * 2352:(lba + 1) * 2352]
    form2 = sect[18] & 0x20
    # igual que el ecm original: sync + cabecera como literal y luego el cuerpo Mode 2
    ecm += ecm_hdr(0, 16) + sect[:16]
    ecm += ecm_hdr(3 if form2 else 2, 1)
    ecm += sect[20:24] + (sect[24:24 + 2324] if form2 else sect[24:24 + 2048])
ecm += bytes([0xFC, 0xFF, 0xFF, 0xFF, 0x3F]) + b"\0\0\0\0"
open(os.path.join(OUT, "prueba.bin.ecm"), "wb").write(ecm)

# ------------------------------------------------------------ PBP
blocks, table = bytearray(), bytearray()
BLK = 0x9300
for k in range(0, len(raw), BLK):
    chunk = raw[k:k + BLK].ljust(BLK, b"\0")
    comp = zlib.compressobj(9, zlib.DEFLATED, -15)
    c = comp.compress(chunk) + comp.flush()
    if len(c) >= BLK:
        c = chunk
    table += struct.pack("<IIII", len(blocks), len(c), 0, 0) + b"\0" * 16
    blocks += c
psar = bytearray(b"PSISOIMG0000".ljust(0x400, b"\0"))
psar = psar.ljust(0x4000, b"\0") + table
psar = psar.ljust(0x100000, b"\0") + blocks
hdr = b"\x00PBP" + struct.pack("<I", 0x10000) + struct.pack("<8I", 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28, 0x28)
open(os.path.join(OUT, "prueba.pbp"), "wb").write(hdr + psar)

# ------------------------------------------------------------ ZIP
with zipfile.ZipFile(os.path.join(OUT, "prueba.zip"), "w", zipfile.ZIP_DEFLATED) as z:
    z.write(bin_path, "prueba.bin")
    z.write(os.path.join(OUT, "prueba.cue"), "prueba.cue")
print("discos de prueba creados en", OUT, "— sectores:", nsect, "XA en LBA", xa_lba)
