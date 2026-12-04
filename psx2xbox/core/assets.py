"""Extracción de recursos del disco: texturas TIM -> PNG, sonidos VAG/VAB -> WAV,
audio XA (streaming) -> WAV y música SEQ -> MIDI.

Busca los formatos estándar del SDK de Sony tanto en archivos sueltos como
dentro de contenedores (escaneo por firmas)."""
from __future__ import annotations
import os
import struct
import wave
from collections import defaultdict
from .disc import Disc

ADPCM_FILTERS = [(0, 0), (60, 0), (115, -52), (98, -55), (122, -60)]


# ------------------------------------------------------------------ TIM
def parse_tim(data: bytes, off: int = 0):
    """Devuelve (ancho, alto, píxeles RGBA bytes, bytes_consumidos) o None."""
    if off + 8 > len(data) or struct.unpack_from("<I", data, off)[0] != 0x10:
        return None
    flags = struct.unpack_from("<I", data, off + 4)[0]
    bpp = flags & 7
    if bpp > 3 or flags & ~0xF:
        return None
    pos = off + 8
    clut = []
    if flags & 8:
        if pos + 12 > len(data):
            return None
        clen, cx, cy, cw, ch = struct.unpack_from("<IHHHH", data, pos)
        if clen < 12 or pos + clen > len(data) or cw == 0 or ch == 0 or cw * ch * 2 + 12 != clen:
            return None
        for k in range(cw * ch):
            clut.append(struct.unpack_from("<H", data, pos + 12 + k * 2)[0])
        pos += clen
    elif bpp in (0, 1):
        return None
    if pos + 12 > len(data):
        return None
    ilen, ix, iy, iw, ih = struct.unpack_from("<IHHHH", data, pos)
    if ilen < 12 or pos + ilen > len(data) or iw == 0 or ih == 0 or iw * ih * 2 + 12 != ilen:
        return None
    px = data[pos + 12:pos + ilen]
    w = {0: iw * 4, 1: iw * 2, 2: iw, 3: iw * 2 // 3}[bpp]
    h = ih
    if w == 0 or w > 4096 or h > 4096:
        return None

    def c15(v):
        r, g, b = (v & 31) << 3, ((v >> 5) & 31) << 3, ((v >> 10) & 31) << 3
        a = 0 if v == 0 else 255
        return bytes((r | r >> 5, g | g >> 5, b | b >> 5, a))

    out = bytearray()
    if bpp == 0:
        for byte in px:
            for nib in (byte & 15, byte >> 4):
                out += c15(clut[nib] if nib < len(clut) else 0)
    elif bpp == 1:
        for byte in px:
            out += c15(clut[byte] if byte < len(clut) else 0)
    elif bpp == 2:
        for k in range(0, len(px) - 1, 2):
            out += c15(struct.unpack_from("<H", px, k)[0])
    else:
        row = iw * 2
        for y in range(h):
            for x in range(w):
                b = px[y * row + x * 3:y * row + x * 3 + 3]
                out += bytes((b[0], b[1], b[2], 255)) if len(b) == 3 else b"\0\0\0\0"
    need = w * h * 4
    out = out[:need] + b"\0" * max(0, need - len(out))
    return w, h, bytes(out), pos + ilen - off


def save_png(path: str, w: int, h: int, rgba: bytes):
    try:
        from PIL import Image
        Image.frombytes("RGBA", (w, h), rgba).save(path)
        return
    except ImportError:
        pass
    # sin Pillow: PNG RGBA mínimo escrito a mano (zlib está en la librería estándar)
    import zlib
    raw = b"".join(b"\0" + rgba[y * w * 4:(y + 1) * w * 4] for y in range(h))

    def chunk(kind: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)

    with open(path, "wb") as fh:
        fh.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
                 + chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))


# --------------------------------------------------------- ADPCM (SPU)
def decode_spu_adpcm(data: bytes) -> list[int]:
    s1 = s2 = 0
    out = []
    for k in range(0, len(data) - 15, 16):
        hdr, flags = data[k], data[k + 1]
        shift, filt = hdr & 15, min((hdr >> 4) & 7, 4)
        f0, f1 = ADPCM_FILTERS[filt]
        for b in data[k + 2:k + 16]:
            for nib in (b & 15, b >> 4):
                t = (nib << 12) & 0xFFFF
                t = t - 0x10000 if t & 0x8000 else t
                s = (t >> shift) if shift <= 12 else (t >> 12)
                s += (s1 * f0 + s2 * f1 + 32) >> 6
                s = max(-32768, min(32767, s))
                out.append(s)
                s2, s1 = s1, s
        if flags & 1 and k > 0 and (flags & 2) == 0:
            break   # fin de la muestra
    return out


def save_wav(path: str, samples: list[int], rate: int, channels: int = 1):
    with wave.open(path, "wb") as w:
        w.setnchannels(channels)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(struct.pack(f"<{len(samples)}h", *samples))


def parse_vag(data: bytes, off: int = 0):
    if data[off:off + 4] != b"VAGp":
        return None
    size = struct.unpack_from(">I", data, off + 12)[0]
    rate = struct.unpack_from(">I", data, off + 16)[0]
    if not (1000 <= rate <= 96000) or size == 0 or off + 48 + size > len(data) + 16:
        return None
    body = data[off + 48:off + 48 + size]
    return rate, decode_spu_adpcm(body), 48 + size


def parse_vab(data: bytes, off: int = 0):
    """VAB (VH+VB juntos): devuelve lista de muestras decodificadas."""
    if data[off:off + 4] != b"pBAV":
        return None
    try:
        ps = struct.unpack_from("<H", data, off + 0x12)[0]
        vs = struct.unpack_from("<H", data, off + 0x16)[0]
        if ps > 128 or vs > 254:
            return None
        sizes_off = off + 0x20 + 128 * 16 + ps * 16 * 32
        sizes = [struct.unpack_from("<H", data, sizes_off + 2 * (k + 1))[0] * 8 for k in range(vs)]
        pos = sizes_off + 512
        out = []
        for s in sizes:
            if s <= 0 or pos + s > len(data):
                break
            out.append(decode_spu_adpcm(data[pos:pos + s]))
            pos += s
        return out, pos - off
    except struct.error:
        return None


# ------------------------------------------------------------------ SEQ
def seq_to_midi(data: bytes, off: int = 0):
    if data[off:off + 4] != b"pQES":
        return None
    reso = struct.unpack_from(">H", data, off + 8)[0] or 480
    tempo = int.from_bytes(data[off + 10:off + 13], "big")
    # el resto es un flujo MIDI estándar con delta-times; termina en FF 2F 00
    body = data[off + 15:]
    end = body.find(b"\xFF\x2F\x00")
    body = body[:end + 3] if end >= 0 else body + b"\x00\xFF\x2F\x00"
    track = b"\x00\xFF\x51\x03" + tempo.to_bytes(3, "big") + body
    midi = b"MThd" + struct.pack(">IHHH", 6, 0, 1, reso) + b"MTrk" + struct.pack(">I", len(track)) + track
    return midi


# --------------------------------------------------------------- XA audio
def decode_xa_sector(data: bytes, coding: int, state: list) -> list[list[int]]:
    """Decodifica los 18 grupos de sonido de un sector XA (4 u 8 bits)."""
    stereo = coding & 1
    eight = (coding >> 4) & 1
    chans = [[], []]
    for g in range(18):
        grp = data[g * 128:(g + 1) * 128]
        if len(grp) < 128:
            break
        units = 4 if eight else 8
        for u in range(units):
            param = grp[4 + u]
            shift = 12 - (param & 15) if not eight else 8 - (param & 15)
            filt = min((param >> 4) & 3, 4)
            f0, f1 = ADPCM_FILTERS[filt]
            ch = (u & 1) if stereo else 0
            s1, s2 = state[ch]
            for j in range(28):
                b = grp[16 + j * 4 + (u if eight else u // 2)]
                if eight:
                    t = b << 8
                else:
                    t = ((b >> 4) if (u & 1) else (b & 15)) << 12
                t &= 0xFFFF
                t = t - 0x10000 if t & 0x8000 else t
                s = (t >> shift) if shift >= 0 else (t << -shift)
                s += (s1 * f0 + s2 * f1 + 32) >> 6
                s = max(-32768, min(32767, s))
                chans[ch].append(s)
                s2, s1 = s1, s
            state[ch] = [s1, s2]
    return chans


def extract_xa(disc: Disc, f, outdir: str, log) -> int:
    """Extrae los canales de audio XA de un archivo (agrupados por canal)."""
    if disc.sectors is None or disc.sectors.sector_size == 2048:
        return 0
    streams = defaultdict(lambda: {"L": [], "R": [], "rate": 37800, "stereo": 0, "state": [[0, 0], [0, 0]]})
    nsect = max(1, (f.size + 2047) // 2048)
    # los archivos XA declaran el tamaño en bloques de 2048 pero ocupan sectores completos
    for k in range(nsect):
        raw = disc.sectors.raw(f.lba + k)
        sh = disc.sectors.subheader(f.lba + k)
        if not sh or not (sh[2] & 0x04) or not (sh[2] & 0x20):
            continue   # no es sector de audio Form 2
        chan, coding = sh[1], sh[3]
        payload = raw[24:24 + 2304] if disc.sectors.sector_size == 2352 else raw[8:8 + 2304]
        st = streams[(sh[0], chan)]
        st["rate"] = 18900 if coding & 4 else 37800
        st["stereo"] = coding & 1
        L, R = decode_xa_sector(payload, coding, st["state"])
        st["L"] += L
        st["R"] += R
    n = 0
    base = os.path.splitext(f.path.strip("/").replace("/", "_"))[0]
    for (fileno, chan), st in sorted(streams.items()):
        if not st["L"]:
            continue
        path = os.path.join(outdir, f"{base}_canal{chan:02d}.wav")
        if st["stereo"]:
            inter = [v for pair in zip(st["L"], st["R"]) for v in pair]
            save_wav(path, inter, st["rate"], 2)
        else:
            save_wav(path, st["L"], st["rate"], 1)
        n += 1
    return n


# ---------------------------------------------------------- extracción
def extract_all(disc: Disc, outdir: str, log=print, progress=None, cancel=lambda: False) -> dict:
    tex_dir = os.path.join(outdir, "texturas")
    snd_dir = os.path.join(outdir, "sonidos")
    xa_dir = os.path.join(outdir, "audio_xa")
    mid_dir = os.path.join(outdir, "musica")
    for d in (tex_dir, snd_dir, xa_dir, mid_dir):
        os.makedirs(d, exist_ok=True)
    counts = {"texturas": 0, "sonidos": 0, "audio_xa": 0, "musica": 0}
    files = [f for f in disc.files if not f.is_dir]
    for idx, f in enumerate(files):
        if cancel():
            break
        if progress:
            progress(idx / max(1, len(files)), f.path)
        name = f.path.strip("/").replace("/", "_")
        stem = os.path.splitext(name)[0]
        ext = os.path.splitext(f.path)[1].upper()
        try:
            if f.xa or ext in (".XA", ".STR"):
                if ext != ".STR":
                    counts["audio_xa"] += extract_xa(disc, f, xa_dir, log)
                continue
            if f.size > 64 * 1024 * 1024:
                continue
            data = disc.read_file(f)
        except Exception as e:  # imagen dañada en ese archivo
            log(f"  aviso: no se pudo leer {f.path}: {e}")
            continue
        # escaneo por firmas (alineadas a 4 bytes)
        off = 0
        found = 0
        n = len(data)
        while off + 8 <= n:
            w = data[off:off + 4]
            res = None
            if w == b"\x10\0\0\0":
                res = parse_tim(data, off)
                if res:
                    tw, th, rgba, used = res
                    save_png(os.path.join(tex_dir, f"{stem}_{off:08X}.png"), tw, th, rgba)
                    counts["texturas"] += 1
                    found += 1
                    off += (used + 3) & ~3
                    continue
            elif w == b"VAGp":
                res = parse_vag(data, off)
                if res:
                    rate, smp, used = res
                    if smp:
                        save_wav(os.path.join(snd_dir, f"{stem}_{off:08X}.wav"), smp, rate)
                        counts["sonidos"] += 1
                    off += (used + 3) & ~3
                    continue
            elif w == b"pBAV":
                res = parse_vab(data, off)
                if res:
                    samples, used = res
                    for k, smp in enumerate(samples):
                        if smp:
                            save_wav(os.path.join(snd_dir, f"{stem}_{off:08X}_{k:03d}.wav"), smp, 22050)
                            counts["sonidos"] += 1
                    off += (used + 3) & ~3
                    continue
            elif w == b"pQES":
                midi = seq_to_midi(data, off)
                if midi:
                    open(os.path.join(mid_dir, f"{stem}_{off:08X}.mid"), "wb").write(midi)
                    counts["musica"] += 1
            off += 4
    if progress:
        progress(1.0, "")
    log(f"Recursos extraídos: {counts['texturas']} texturas, {counts['sonidos']} sonidos, "
        f"{counts['audio_xa']} pistas XA, {counts['musica']} secuencias MIDI")
    return counts
