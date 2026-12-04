/* Hardware de E/S: controlador de interrupciones, DMA, timers, VBlank,
 * puerto del mando (SIO0) y SPU (stub). El CD-ROM está en cdrom.c y el MDEC en mdec.c. */
#include "psxrt.h"

uint32_t hw_istat, hw_imask;
int hw_vblank_odd;

/* ---------------------------------------------------------------- reloj */
#define CPU_HZ 33868800ull
static uint64_t next_vblank;
static uint64_t frame_cycles;
static uint64_t frame_count;

/* ------------------------------------------------------------------ DMA */
static uint32_t dma_madr[7], dma_bcr[7], dma_chcr[7];
static uint32_t dpcr = 0x07654321, dicr;
static int mdec_out_wait;   /* DMA1 arrancado antes de que el MDEC tenga datos */
static void dma_run(int ch);
static void dicr_update(void);

/* --------------------------------------------------------------- timers */
static struct { uint32_t mode, target; uint64_t base; } tmr[3];
static uint64_t tmr_irq_at[3];   /* ciclo de la próxima IRQ del timer (UINT64_MAX = ninguna) */
static int tmr_fired[3];         /* modo "una sola vez": ya disparó */
static void tmr_plan(int n);

/* ----------------------------------------------------------- mando SIO0 */
static uint32_t joy_ctrl, joy_mode, joy_baud;
static uint8_t joy_rx;
static int joy_rx_ready, joy_step, joy_device;   /* 1 = mando, 2 = memory card */
static int joy_ack;                         /* el último byte recibirá /ACK */
static int joy_irq_flag;                    /* JOY_STAT bit 9 */
static uint64_t joy_ack_at = UINT64_MAX;    /* ciclo del pulso /ACK pendiente */
static uint64_t joy_ack_end;                /* fin del último pulso /ACK (0 = ninguno) */
#define JOY_ACK_LEN 100                     /* la línea /ACK baja ~3 µs */

/* ------------------------------------------------------------------ SPU */
static uint16_t spu_regs[0x200];
static uint8_t spu_ram[0x80000];
static uint32_t spu_addr;

/* ------------------------------------------------------------ memoria IO */
static uint32_t memctrl[16];

void hw_reset(void) {
    hw_istat = hw_imask = 0;
    memset(dma_madr, 0, sizeof(dma_madr)); memset(dma_bcr, 0, sizeof(dma_bcr)); memset(dma_chcr, 0, sizeof(dma_chcr));
    dpcr = 0x07654321; dicr = 0;
    memset(tmr, 0, sizeof(tmr));
    for (int n = 0; n < 3; n++) { tmr_irq_at[n] = UINT64_MAX; tmr_fired[n] = 0; }
    memset(spu_regs, 0, sizeof(spu_regs));
    joy_ctrl = joy_mode = joy_baud = 0; joy_rx_ready = 0; joy_step = 0; joy_device = 0;
    joy_ack = 0; joy_irq_flag = 0; joy_ack_at = UINT64_MAX; joy_ack_end = 0;
    frame_cycles = CPU_HZ / 60;
    next_vblank = frame_cycles;
    frame_count = 0;
    cpu.next_event = next_vblank;
    mdec_out_wait = 0;
    cdrom_reset();
    mdec_reset();
}

/* DMA1 esperaba datos del MDEC: lanzarlo cuando los haya */
static void mdec_kick(void) {
    if (mdec_out_wait && mdec_out_ready()) { mdec_out_wait = 0; dma_run(1); }
}

void hw_irq(int n) {
    hw_istat |= 1u << n;
    cpu.next_event = cpu.cycles;   /* revisar en el próximo punto seguro */
}

/* Atiende los eventos cuyo momento ya pasó y programa el siguiente */
void hw_schedule(void) {
    if (cpu.cycles >= next_vblank) {
        gpu_display_t d;
        gpu_get_display(&d);
        frame_cycles = d.pal ? CPU_HZ / 50 : CPU_HZ / 60;   /* región: 50 Hz o 60 Hz según la GPU */
        next_vblank += frame_cycles;
        if (next_vblank <= cpu.cycles) next_vblank = cpu.cycles + frame_cycles;
        hw_vblank_odd ^= 1;
        frame_count++;
        hw_istat |= 1u << IRQ_VBLANK;
        plat_frame();
        if (plat_input.quit) psx_exit(0);
    }
    for (int n = 0; n < 3; n++) {
        if (cpu.cycles < tmr_irq_at[n]) continue;
        hw_istat |= 1u << (IRQ_TMR0 + n);
        tmr[n].mode |= (tmr[n].mode & 0x10) ? 0x800u : 0x1000u;   /* llegó al objetivo / a FFFFh */
        tmr_fired[n] = 1;
        tmr_plan(n);
    }
    if (cpu.cycles >= joy_ack_at) {                 /* pulso /ACK del mando o la tarjeta */
        joy_ack_at = UINT64_MAX;
        if (joy_ctrl & 0x1000) { joy_irq_flag = 1; hw_istat |= 1u << IRQ_PAD; }
    }
    cdrom_tick();
    uint64_t next = next_vblank < cdrom_next_event ? next_vblank : cdrom_next_event;
    for (int n = 0; n < 3; n++) if (tmr_irq_at[n] < next) next = tmr_irq_at[n];
    if (joy_ack_at < next) next = joy_ack_at;
    cpu.next_event = next;
}

/* --------------------------------------------------------------- timers */
static uint64_t tmr_div(int n) {
    if (n == 2 && (tmr[n].mode & 0x200)) return 8;
    if (n == 1 && (tmr[n].mode & 0x100)) return 2146;   /* fuente HBlank (aprox.) */
    if (n == 0 && (tmr[n].mode & 0x100)) return 5;      /* reloj de píxel (aprox.) */
    return 1;
}

static uint32_t tmr_value(int n) {
    uint64_t elapsed = (cpu.cycles - tmr[n].base) / tmr_div(n);
    uint32_t target = tmr[n].target ? tmr[n].target : 0x10000;
    if (tmr[n].mode & 0x08) return (uint32_t)(elapsed % (target + 1)) & 0xFFFF;
    return (uint32_t)elapsed & 0xFFFF;
}

/* Calcula cuándo el timer n pide la próxima IRQ (bit 4: al llegar al objetivo,
 * bit 5: al llegar a FFFFh; bit 6: repetir, si no, solo una vez) */
static void tmr_plan(int n) {
    uint32_t m = tmr[n].mode;
    tmr_irq_at[n] = UINT64_MAX;
    if (!(m & 0x30) || (!(m & 0x40) && tmr_fired[n])) return;
    uint64_t d = tmr_div(n), el = (cpu.cycles - tmr[n].base) / d;
    uint64_t target = tmr[n].target ? tmr[n].target : 0x10000;
    uint64_t period = (m & 0x08) ? target + 1 : 0x10000;
    uint64_t best = UINT64_MAX;
    if ((m & 0x10) && target < period) {
        uint64_t k = el - el % period + target;
        if (k <= el) k += period;
        best = k;
    }
    if ((m & 0x20) && period == 0x10000) {
        uint64_t k = el - el % period + 0xFFFF;
        if (k <= el) k += period;
        if (k < best) best = k;
    }
    if (best != UINT64_MAX) tmr_irq_at[n] = tmr[n].base + best * d;
}

static void tmr_changed(int n) {
    tmr_plan(n);
    if (tmr_irq_at[n] < cpu.next_event) cpu.next_event = tmr_irq_at[n];
}

/* ------------------------------------------------------------ mando SIO0 */
/* Cada byte que el aparato acepta (todos menos el último) lo confirma con un
 * pulso /ACK; con JOY_CTRL bit 12 activo ese pulso pide la IRQ 7. Los drivers
 * por interrupción (libpad) esperan esa IRQ para mandar el byte siguiente. */
static uint8_t joy_exchange(uint8_t tx) {
    uint16_t b = (uint16_t)~plat_input.buttons;   /* el mando usa lógica invertida */
    int slot = (joy_ctrl >> 13) & 1;
    joy_ack = 0;
    if (joy_step == 0) {
        if (tx == 0x01 && slot == 0) { joy_device = 1; joy_step = 1; joy_ack = 1; return 0xFF; }
        if (tx == 0x81) { int more; memcard_exchange(slot, 1, tx, &more); joy_device = 2; joy_step = 1; joy_ack = more; return 0xFF; }
        joy_device = 0;
        return 0xFF;
    }
    if (joy_device == 1) {
        switch (joy_step++) {
        case 1: joy_ack = 1; return 0x41;          /* ID: mando digital */
        case 2: joy_ack = 1; return 0x5A;
        case 3: joy_ack = 1; return b & 0xFF;
        case 4: joy_step = 0; return b >> 8;       /* último byte: sin /ACK */
        }
    }
    if (joy_device == 2) {
        int more;
        uint8_t r = memcard_exchange(slot, 0, tx, &more);
        if (!more) joy_step = 0;
        joy_ack = more;
        return r;
    }
    joy_step = 0;
    return 0xFF;
}

/* Byte enviado: el /ACK llega tras transmitir 8 bits (JOY_BAUD ciclos por bit) */
static void joy_sent(void) {
    if (!joy_ack) { joy_ack_at = UINT64_MAX; return; }
    uint32_t bit = joy_baud ? joy_baud : 0x88;
    joy_ack_at = cpu.cycles + bit * 8 + 100;
    joy_ack_end = joy_ack_at + JOY_ACK_LEN;
    if (joy_ack_at < cpu.next_event) cpu.next_event = joy_ack_at;
}

/* JOY_STAT bit 7: nivel de la línea /ACK (1 = baja), solo durante el pulso */
static int joy_ack_low(void) {
    return joy_ack_end && cpu.cycles >= joy_ack_end - JOY_ACK_LEN && cpu.cycles < joy_ack_end;
}

/* ------------------------------------------------------------------ DMA */
static void dma_run(int ch) {
    uint32_t chcr = dma_chcr[ch];
    uint32_t addr = dma_madr[ch] & 0x1FFFFC;
    int sync = (chcr >> 9) & 3;
    int to_dev = chcr & 1;
    int step = (chcr & 2) ? -4 : 4;
    if (ch == 2 && sync == 2) {                  /* GPU, lista enlazada */
        int guard = 0;
        for (;;) {
            uint32_t hdr = RD32(addr | 0x80000000u);
            uint32_t n = hdr >> 24;
            for (uint32_t i = 0; i < n; i++) gpu_write_gp0(RD32(((addr + 4 + i * 4) & 0x1FFFFC) | 0x80000000u));
            if (hdr & 0x800000) break;
            addr = hdr & 0x1FFFFC;
            if (++guard > 0x100000) break;
        }
        dma_madr[ch] = 0x00FFFFFF;
    } else if (ch == 6) {                        /* OTC: limpiar tabla de orden */
        uint32_t n = dma_bcr[ch] & 0xFFFF; if (!n) n = 0x10000;
        for (uint32_t i = 0; i < n; i++) {
            uint32_t a = (addr - i * 4) & 0x1FFFFC;
            WR32(a | 0x80000000u, (i == n - 1) ? 0x00FFFFFF : ((a - 4) & 0x1FFFFF));
        }
    } else {
        uint32_t words;
        if (sync == 0) { words = dma_bcr[ch] & 0xFFFF; if (!words) words = 0x10000; }
        else words = (dma_bcr[ch] & 0xFFFF) * (dma_bcr[ch] >> 16);
        for (uint32_t i = 0; i < words; i++) {
            uint32_t a = (addr & 0x1FFFFC) | 0x80000000u;
            if (ch == 2) {
                if (to_dev) gpu_write_gp0(RD32(a)); else WR32(a, gpu_read());
            } else if (ch == 3) {
                if (!to_dev) WR32(a, cdrom_dma_word());       /* CD-ROM -> RAM */
            } else if (ch == 4) {
                if (to_dev) { uint32_t w = RD32(a); memcpy(&spu_ram[spu_addr & 0x7FFFC], &w, 4); spu_addr += 4; }
                else { uint32_t w; memcpy(&w, &spu_ram[spu_addr & 0x7FFFC], 4); WR32(a, w); spu_addr += 4; }
            } else if (ch == 0) {
                if (to_dev) mdec_write_cmd(RD32(a));          /* RAM -> MDEC (datos comprimidos) */
            } else if (ch == 1) {
                if (!to_dev) WR32(a, mdec_read_data());       /* MDEC -> RAM (píxeles) */
            }
            addr += step;
        }
        if (sync != 0) dma_madr[ch] = addr;
    }
    dma_chcr[ch] &= ~((1u << 24) | (1u << 28));
    /* interrupción de DMA: el aviso del canal solo se marca si está activado (bits 16-22) */
    if (dicr & (1u << (16 + ch))) dicr |= 1u << (24 + ch);
    dicr_update();
}

/* Bit 31 de DICR (petición de IRQ 3): forzado (bit 15) o, con el bit 23 activo,
 * algún canal con aviso y activación a la vez. La IRQ salta al pasar de 0 a 1. */
static void dicr_update(void) {
    int on = (dicr & 0x8000u) || ((dicr & 0x800000u) && ((dicr >> 24) & (dicr >> 16) & 0x7F));
    if (on && !(dicr & 0x80000000u)) { dicr |= 0x80000000u; hw_irq(IRQ_DMA); }
    else if (!on) dicr &= ~0x80000000u;
}

/* ------------------------------------------------------------- lecturas */
uint32_t hw_read(uint32_t p, int size) {
    uint32_t off = p - 0x1F801000;
    (void)size;
    if (off < 0x40) return memctrl[(off >> 2) & 15];
    if (p == 0x1F801040) {
        uint8_t v = joy_rx; joy_rx_ready = 0; joy_rx = 0xFF; return v;
    }
    if (p == 0x1F801044) return 0x05 | (joy_rx_ready ? 0x02 : 0) | (joy_ack_low() ? 0x80 : 0) | (joy_irq_flag ? 0x200 : 0);
    if (p == 0x1F801048) return joy_mode;
    if (p == 0x1F80104A) return joy_ctrl;
    if (p == 0x1F80104E) return joy_baud;
    if (p == 0x1F801060) return 0x00000B88;
    if (p == 0x1F801070) return hw_istat;
    if (p == 0x1F801074) return hw_imask;
    if (p >= 0x1F801080 && p < 0x1F801100) {   /* DMA (también lecturas de 8/16 bits) */
        uint32_t pa = p & ~3u, v = 0;
        int ch = (pa - 0x1F801080) >> 4, reg = (pa >> 2) & 3;
        if (pa == 0x1F8010F0) v = dpcr;
        else if (pa == 0x1F8010F4) v = dicr;
        else if (ch < 7) v = reg == 0 ? dma_madr[ch] : reg == 1 ? dma_bcr[ch] : reg == 2 ? dma_chcr[ch] : 0;
        return v >> ((p & 3) * 8);
    }
    if (p >= 0x1F801100 && p < 0x1F801130) {
        int n = (p - 0x1F801100) >> 4, reg = (p >> 2) & 3;
        if (reg == 0) return tmr_value(n);
        if (reg == 1) { uint32_t m = tmr[n].mode; tmr[n].mode &= ~0x1800u; return m | 0x400; }
        return tmr[n].target;
    }
    if (p >= 0x1F801800 && p < 0x1F801804) {   /* CD-ROM */
        uint32_t v = cdrom_read(p);
        if (size >= 2) v |= (uint32_t)cdrom_read(p + 1) << 8;
        if (size == 4) v |= ((uint32_t)cdrom_read(p + 2) << 16) | ((uint32_t)cdrom_read(p + 3) << 24);
        return v;
    }
    if (p == 0x1F801810) return gpu_read();
    if (p == 0x1F801814) return gpu_status();
    if (p == 0x1F801820) return mdec_read_data();
    if (p == 0x1F801824) return mdec_status();
    if (p >= 0x1F801C00 && p < 0x1F802000) {       /* SPU */
        uint32_t r = (p - 0x1F801C00) >> 1;
        if (r == 0xD7) return spu_regs[0xD5] & 0x3F;   /* SPUSTAT refleja SPUCNT */
        uint32_t v = spu_regs[r & 0x1FF];
        if (size == 4) v |= (uint32_t)spu_regs[(r + 1) & 0x1FF] << 16;
        return v;
    }
    return 0;
}

/* ------------------------------------------------------------ escrituras */
void hw_write(uint32_t p, uint32_t v, int size) {
    uint32_t off = p - 0x1F801000;
    if (off < 0x40) { memctrl[(off >> 2) & 15] = v; return; }
    if (p == 0x1F801040) { joy_rx = joy_exchange((uint8_t)v); joy_rx_ready = 1; joy_sent(); return; }
    if (p == 0x1F801048) { joy_mode = v & 0xFFFF; return; }
    if (p == 0x1F80104A) {
        joy_ctrl = v & 0xFFFF;
        if (v & 0x10) joy_irq_flag = 0;                      /* reconocer: borra JOY_STAT bit 9 */
        if (v & 0x40) { joy_step = 0; joy_ctrl = 0; joy_irq_flag = 0; joy_ack_at = UINT64_MAX; joy_ack_end = 0; }   /* reset */
        if (!(v & 0x02)) { joy_step = 0; joy_ack_at = UINT64_MAX; joy_ack_end = 0; }                                /* deselección */
        return;
    }
    if (p == 0x1F80104E) { joy_baud = v & 0xFFFF; return; }
    if (p == 0x1F801070) { hw_istat &= v; return; }      /* escribir 0 = reconocer */
    if (p == 0x1F801074) { hw_imask = v & 0x7FF; cpu.next_event = cpu.cycles; return; }
    if (p >= 0x1F801080 && p < 0x1F801100) {
        /* Los registros de DMA son de 32 bits, pero se pueden escribir por bytes o
         * medias palabras (libcd activa la IRQ de cada canal con un sb en DICR+2) */
        uint32_t pa = p & ~3u, sh = (p & 3) * 8;
        uint32_t mask = size >= 4 ? 0xFFFFFFFFu : ((size == 2 ? 0xFFFFu : 0xFFu) << sh);
        uint32_t val = (v << sh) & mask;
        if (pa == 0x1F8010F0) { dpcr = (dpcr & ~mask) | val; return; }
        if (pa == 0x1F8010F4) {
            uint32_t ack = val & 0x7F000000u;               /* escribir 1 borra el aviso */
            uint32_t ctl = mask & 0x00FF803Fu;
            dicr = (dicr & ~ctl & ~ack) | (val & ctl);
            dicr_update();
            return;
        }
        int ch = (pa - 0x1F801080) >> 4, reg = (pa >> 2) & 3;
        if (ch >= 7 || reg == 3) return;
        if (reg == 0) dma_madr[ch] = ((dma_madr[ch] & ~mask) | val) & 0xFFFFFF;
        else if (reg == 1) dma_bcr[ch] = (dma_bcr[ch] & ~mask) | val;
        else {
            v = (dma_chcr[ch] & ~mask) | val;
            dma_chcr[ch] = v;
            if (v & (1u << 24)) {
                int sync = (v >> 9) & 3;
                if (sync != 0 || (v & (1u << 28))) {
                    if (ch == 1 && !mdec_out_ready()) mdec_out_wait = 1;   /* espera a DMA0 */
                    else dma_run(ch);
                    if (ch == 0) mdec_kick();
                }
            } else if (ch == 1) mdec_out_wait = 0;
        }
        return;
    }
    if (p >= 0x1F801100 && p < 0x1F801130) {
        int n = (p - 0x1F801100) >> 4, reg = (p >> 2) & 3;
        if (reg == 0) tmr[n].base = cpu.cycles - (v & 0xFFFF) * tmr_div(n);
        else if (reg == 1) { tmr[n].mode = v & 0x3FF; tmr[n].base = cpu.cycles; tmr_fired[n] = 0; }
        else tmr[n].target = v & 0xFFFF;
        tmr_changed(n);
        return;
    }
    if (p >= 0x1F801800 && p < 0x1F801804) { cdrom_write(p, (uint8_t)v); return; }
    if (p == 0x1F801810) { gpu_write_gp0(v); return; }
    if (p == 0x1F801814) { gpu_write_gp1(v); return; }
    if (p == 0x1F801820) { mdec_write_cmd(v); mdec_kick(); return; }
    if (p == 0x1F801824) { mdec_write_ctrl(v); if (v & 0x80000000u) mdec_out_wait = 0; return; }
    if (p >= 0x1F801C00 && p < 0x1F802000) {
        uint32_t r = (p - 0x1F801C00) >> 1;
        spu_regs[r & 0x1FF] = (uint16_t)v;
        if (size == 4) spu_regs[(r + 1) & 0x1FF] = (uint16_t)(v >> 16);
        if (r == 0xD3) spu_addr = (v & 0xFFFF) * 8;             /* dirección de transferencia */
        if (r == 0xD4) { memcpy(&spu_ram[spu_addr & 0x7FFFE], &v, 2); spu_addr += 2; }  /* FIFO */
        return;
    }
}
