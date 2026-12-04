/* Unidad de CD-ROM de PlayStation (controlador en 0x1F801800-0x1F801803).
 *
 * Lee los sectores de la imagen del disco que viaja en la carpeta del juego
 * (disco.bin: sectores de 2352 bytes, o 2048 si viene de una ISO). Implementa
 * los comandos que usan libcd y la BIOS: Getstat, Setloc, ReadN/ReadS, Pause,
 * Init, Setmode, SeekL/P, GetlocL/P, GetTN, GetTD, GetID, Test, ReadTOC...
 * Referencia: documentación psx-spx (sección "CDROM Controller").
 * El audio CD-DA y XA-ADPCM todavía no suena: esos sectores se saltan igual
 * que hace la consola cuando los envía al SPU. */
#include "psxrt.h"
#include <stdio.h>
#include <stdlib.h>

#define CD_HZ 33868800u
static const uint8_t SYNC[12] = { 0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0 };

static FILE *disc;
static int disc_ss;                 /* 2352 o 2048 */
static uint32_t disc_sectors;
static char region = 'A';           /* SCEA / SCEE / SCEI */

/* registros y FIFOs */
static uint8_t idx, ien, ifl, mode, stat;
static uint8_t param[16]; static int nparam;
static uint8_t resp[16]; static int nresp, presp;
static uint8_t fifo[2352]; static int nfifo, pfifo;
static uint8_t sector[2352];        /* último sector leído (completo, con sync) */
static int sector_ready;
static uint32_t seek_lba, cur_lba; static int seek_pending;
static uint8_t filt_file, filt_chan;
static uint64_t read_at;            /* ciclo del próximo sector (0 = sin lectura) */
uint64_t cdrom_next_event = ~0ull;

/* cola de respuestas: el controlador entrega una interrupción a la vez y
 * espera a que el juego la reconozca antes de entregar la siguiente */
typedef struct { uint8_t irq, n; uint8_t b[12]; int32_t lba; uint64_t at; } cd_resp_t;
static cd_resp_t q[8];
static int qn;

static uint8_t bcd(uint32_t v) { return (uint8_t)(((v / 10) << 4) | (v % 10)); }
static uint32_t unbcd(uint8_t v) { return (v >> 4) * 10 + (v & 15); }
static uint32_t period(void) { return (mode & 0x80) ? CD_HZ / 150 : CD_HZ / 75; }

/* ----------------------------------------------------------- imagen */
static void read_raw(uint32_t lba, uint8_t *out) {
    memset(out, 0, 2352);
    uint32_t a = lba + 150;
    if (disc && lba < disc_sectors) {
        if (disc_ss == 2352) {
            fseek(disc, (long)lba * 2352, SEEK_SET);
            if (fread(out, 1, 2352, disc) == 2352) return;
        } else {
            fseek(disc, (long)lba * 2048, SEEK_SET);
            fread(out + 24, 1, 2048, disc);
            out[18] = out[22] = 0x08;          /* subencabezado: datos, Form 1 */
        }
    }
    memcpy(out, SYNC, 12);
    out[12] = bcd(a / 4500); out[13] = bcd((a / 75) % 60); out[14] = bcd(a % 75); out[15] = 2;
}

static void open_disc(void) {
    char path[260];
    const char *p = NULL;
#ifndef NXDK
    p = getenv("PSX_DISC");
#endif
    if (!p) p = plat_data_path("disco.bin", path, sizeof(path));
    disc = fopen(p, "rb");
    if (!disc) { psx_log("[cdrom] sin disco (%s no encontrado)\n", p); return; }
    uint8_t head[12] = { 0 };
    fread(head, 1, 12, disc);
    fseek(disc, 0, SEEK_END);
    long size = ftell(disc);
    disc_ss = memcmp(head, SYNC, 12) == 0 ? 2352 : 2048;
    disc_sectors = (uint32_t)(size / disc_ss);
    /* región: texto de licencia del sector 4 */
    uint8_t s[2352];
    read_raw(4, s);
    region = 'A';                       /* sin texto de licencia (homebrew): América */
    int japan = 0;
    for (int i = 24; i < 24 + 2048 - 6; i++) {
        if (!memcmp(s + i, "Europe", 6)) { region = 'E'; japan = 0; break; }
        if (!memcmp(s + i, "Amer", 4)) { region = 'A'; japan = 0; break; }
        if (!memcmp(s + i, "Inc.", 4)) japan = 1;
    }
    if (japan) region = 'I';
    psx_log("[cdrom] disco: %s, %u sectores de %d bytes, región SCE%c\n", p, disc_sectors, disc_ss, region);
}

/* ------------------------------------------------------ interrupciones */
static void update_next(void) {
    uint64_t n = read_at ? read_at : ~0ull;
    if (qn && q[0].at < n) n = q[0].at;
    cdrom_next_event = n;
    if (n < cpu.next_event) cpu.next_event = n;
}

static void push(uint8_t irq, const uint8_t *b, int n, uint32_t delay, int32_t lba) {
    if (qn == 8) return;
    cd_resp_t *r = &q[qn++];
    r->irq = irq; r->n = (uint8_t)n; r->lba = lba;
    memcpy(r->b, b, n);
    uint64_t base = qn > 1 ? q[qn - 2].at : cpu.cycles;
    r->at = (base > cpu.cycles ? base : cpu.cycles) + delay;
    update_next();
}

static void ack1(uint32_t delay) { uint8_t s = stat; push(3, &s, 1, delay, -1); }
static void err(uint8_t code) { uint8_t b[2] = { (uint8_t)(stat | 1), code }; push(5, b, 2, 25000, -1); }

/* entrega la respuesta de la cabeza de la cola si la anterior fue reconocida */
static void deliver(void) {
    if (!qn || (ifl & 7) || q[0].at > cpu.cycles) return;
    cd_resp_t r = q[0];
    memmove(q, q + 1, sizeof(cd_resp_t) * (size_t)(--qn));
    if (r.lba >= 0) {                     /* sector listo: cargar el búfer de datos */
        read_raw((uint32_t)r.lba, sector);
        sector_ready = 1;
        r.b[0] = stat;
    }
    memcpy(resp, r.b, r.n); nresp = r.n; presp = 0;
    ifl = (uint8_t)((ifl & ~7) | r.irq);
    if (ifl & ien & 0x1F) hw_irq(IRQ_CDROM);
    update_next();
}

static void start_read(void) {
    if (seek_pending) { cur_lba = seek_lba; seek_pending = 0; }
    stat = (stat & ~0xE0) | 0x22;         /* motor encendido + leyendo */
    read_at = cpu.cycles + period() + 20000;
}

/* Con XA activado (Setmode bit 6), los sectores de audio en tiempo real van al
 * SPU y nunca llegan a la CPU. El filtro (bit 3) solo decide qué canal XA suena,
 * no afecta a los sectores de datos. */
static int sector_wanted(const uint8_t *s) {
    if (s[15] != 2) return 1;
    if ((mode & 0x40) && (s[18] & 0x44) == 0x44) return 0;
    return 1;
}

/* llamado por el planificador del hardware */
void cdrom_tick(void) {
    if (read_at && cpu.cycles >= read_at) {
        uint32_t lba = cur_lba++;
        read_at += period();
        if (lba >= disc_sectors) {
            read_at = 0; stat &= ~0x20;
            uint8_t b[2] = { (uint8_t)(stat | 1), 0x04 };
            push(5, b, 2, 0, -1);
        } else {
            uint8_t s[2352];
            read_raw(lba, s);
            if (sector_wanted(s)) {
                int pending = 0;
                for (int i = 0; i < qn; i++) if (q[i].lba >= 0) pending = 1;
                if (!pending) { uint8_t st = stat; push(1, &st, 1, 0, (int32_t)lba); }
            }
        }
    }
    deliver();
    update_next();
}


/* ------------------------------------------------------------ comandos */
static void command(uint8_t cmd) {
    if (!disc && cmd != 0x19 && cmd != 0x0A && cmd != 0x01) { stat |= 0x10; ack1(5000); nparam = 0; return; }
    const uint32_t D1 = 25000, D2 = 120000;
    switch (cmd) {
    case 0x01: ack1(D1); break;                                           /* Getstat */
    case 0x02:                                                            /* Setloc */
        seek_lba = (unbcd(param[0]) * 60 + unbcd(param[1])) * 75 + unbcd(param[2]);
        seek_lba = seek_lba >= 150 ? seek_lba - 150 : 0;
        seek_pending = 1; ack1(D1); break;
    case 0x03: ack1(D1); break;                                           /* Play (CD-DA: sin sonido aún) */
    case 0x06: case 0x1B: ack1(D1); start_read(); break;                  /* ReadN / ReadS */
    case 0x07: stat |= 0x02; ack1(D1); { uint8_t s = stat; push(2, &s, 1, D2, -1); } break; /* MotorOn */
    case 0x08: read_at = 0; stat = 0; ack1(D1); { uint8_t s = 0; push(2, &s, 1, D2, -1); } break; /* Stop */
    case 0x09: ack1(D1); read_at = 0; stat &= ~0xE0; { uint8_t s = stat; push(2, &s, 1, D2, -1); } break; /* Pause */
    case 0x0A:                                                            /* Init */
        ack1(D1); mode = 0; read_at = 0; stat = 0x02; { uint8_t s = stat; push(2, &s, 1, D2, -1); } break;
    case 0x0B: case 0x0C: ack1(D1); break;                                /* Mute / Demute */
    case 0x0D: filt_file = param[0]; filt_chan = param[1]; ack1(D1); break; /* Setfilter */
    case 0x0E: mode = param[0]; ack1(D1); break;                          /* Setmode */
    case 0x0F: { uint8_t b[6] = { stat, mode, 0, filt_file, filt_chan, 0 }; push(3, b, 6, D1, -1); break; } /* Getparam */
    case 0x10: { uint8_t b[8]; memcpy(b, sector + 12, 4); memcpy(b + 4, sector + 16, 4); push(3, b, 8, D1, -1); break; } /* GetlocL */
    case 0x11: {                                                          /* GetlocP */
        uint32_t l = cur_lba ? cur_lba - 1 : 0, a = l + 150;
        uint8_t b[8] = { 1, 1, bcd(l / 4500), bcd((l / 75) % 60), bcd(l % 75), bcd(a / 4500), bcd((a / 75) % 60), bcd(a % 75) };
        push(3, b, 8, D1, -1); break;
    }
    case 0x13: { uint8_t b[3] = { stat, 1, 1 }; push(3, b, 3, D1, -1); break; }   /* GetTN: una pista */
    case 0x14: {                                                          /* GetTD */
        uint32_t a = (param[0] == 0) ? disc_sectors + 150 : 150;
        uint8_t b[3] = { stat, bcd(a / 4500), bcd((a / 75) % 60) };
        push(3, b, 3, D1, -1); break;
    }
    case 0x15: case 0x16:                                                 /* SeekL / SeekP */
        if (seek_pending) { cur_lba = seek_lba; seek_pending = 0; }
        read_at = 0; stat = (stat & ~0xE0) | 0x02;
        ack1(D1); { uint8_t s = stat; push(2, &s, 1, D2, -1); } break;
    case 0x19:                                                            /* Test */
        if (param[0] == 0x20) { uint8_t b[4] = { 0x97, 0x01, 0x10, 0xC2 }; push(3, b, 4, D1, -1); }
        else ack1(D1);
        break;
    case 0x1A: {                                                          /* GetID */
        ack1(D1);
        if (!disc) { uint8_t b[8] = { 0x08, 0x40, 0, 0, 0, 0, 0, 0 }; push(5, b, 8, D2, -1); break; }
        uint8_t b[8] = { 0x02, 0x00, 0x20, 0x00, 'S', 'C', 'E', (uint8_t)region };
        push(2, b, 8, D2, -1); break;
    }
    case 0x1E: ack1(D1); { uint8_t s = stat; push(2, &s, 1, D2 * 4, -1); } break;  /* ReadTOC */
    default: err(0x40); break;
    }
    nparam = 0;
}

/* --------------------------------------------------------- registros */
void cdrom_reset(void) {
    if (!disc) open_disc();
    /* ien = 1Fh: la BIOS deja las IRQ del CD activadas tras arrancar el juego
     * desde el disco, y libcd (CD_init) cuenta con ello para su primer comando */
    idx = 0; ien = 0x1F; ifl = 0; mode = 0; stat = disc ? 0x02 : 0x10;
    nparam = nresp = presp = nfifo = pfifo = 0; qn = 0; read_at = 0; seek_pending = 0;
    cur_lba = seek_lba = 0; sector_ready = 0;
    cdrom_next_event = ~0ull;
}

uint8_t cdrom_read(uint32_t reg) {
    reg &= 3;
    if (reg == 0) {
        uint8_t v = idx;
        if (nparam == 0) v |= 0x08;                      /* FIFO de parámetros vacío */
        if (nparam < 16) v |= 0x10;                      /* ... y no lleno */
        if (presp < nresp) v |= 0x20;                    /* hay respuesta */
        if (pfifo < nfifo) v |= 0x40;                    /* hay datos */
        return v;
    }
    if (reg == 1) return presp < nresp ? resp[presp++] : 0;
    if (reg == 2) return pfifo < nfifo ? fifo[pfifo++] : 0;
    if (idx & 1) return (uint8_t)(ifl | 0xE0);
    return (uint8_t)(ien | 0xE0);
}

void cdrom_write(uint32_t reg, uint8_t v) {
    reg &= 3;
    if (reg == 0) { idx = v & 3; return; }
    switch ((idx << 2) | reg) {
    case 0x01: command(v); break;                                         /* índice 0: comando */
    case 0x02: if (nparam < 16) param[nparam++] = v; break;               /* parámetro */
    case 0x03:                                                            /* petición de datos */
        /* Pedir datos con el búfer aún a medio leer no lo recarga (igual que la
         * consola): libcd lee la cabecera, vuelve a escribir 80h y sigue con los datos */
        if ((v & 0x80) && sector_ready && pfifo >= nfifo) {
            if (mode & 0x20) {                       /* sector completo: cabecera + subencabezado + datos */
                if (sector[15] == 1) {               /* Mode 1: no tiene subencabezado */
                    memcpy(fifo, sector + 12, 4);
                    memset(fifo + 4, 0, 8);
                    memcpy(fifo + 12, sector + 16, 2048);
                    nfifo = 12 + 2048;
                } else {
                    memcpy(fifo, sector + 12, 2340);
                    nfifo = 2340;
                }
            } else {                                 /* solo los 2048 bytes de datos */
                memcpy(fifo, sector + (sector[15] == 1 ? 16 : 24), 2048);
                nfifo = 2048;
            }
            pfifo = 0;
        } else if (!(v & 0x80)) { nfifo = pfifo = 0; }
        break;
    case 0x06: ien = v & 0x1F; break;                                     /* índice 1: máscara */
    case 0x07:                                                            /* reconocer IRQ */
        ifl &= (uint8_t)~(v & 0x1F);
        if (v & 0x40) nparam = 0;
        if (!(ifl & 7)) { nresp = presp = 0; deliver(); }
        break;
    default: break;                                                       /* volumen (índices 2 y 3) */
    }
}

/* DMA3: copia el búfer de datos a la RAM */
uint32_t cdrom_dma_word(void) {
    uint32_t w = 0;
    for (int k = 0; k < 4; k++) w |= (uint32_t)(pfifo < nfifo ? fifo[pfifo++] : 0) << (k * 8);
    return w;
}

