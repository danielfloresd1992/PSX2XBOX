/* BIOS en alto nivel (HLE): implementa en C las funciones más usadas de las
 * tablas A0h/B0h/C0h del kernel de PlayStation, para no necesitar la BIOS
 * original. Las funciones no implementadas devuelven 0 y se registran una vez. */
#include "psxrt.h"
#include <setjmp.h>
#include <stdio.h>
#include <string.h>

int bios_hle_enabled = 1;
static uint32_t rand_seed = 1;
static uint8_t warned[3][256];
static uint32_t heap_ptr, heap_end;

int bios_hle_is_vector(uint32_t addr) {
    uint32_t p = addr & 0x1FFFFFFF;
    return p == 0xA0 || p == 0xB0 || p == 0xC0;
}

static void put(int c) { plat_putchar(c); }

/* Lee el argumento variable número k (k=0 es el primero después del formato) */
static uint32_t vararg(int k) {
    if (k < 3) return R(5 + k);
    return RD32(R(29) + 16 + 4 * (k - 3));
}

static void out_num(uint32_t v, int base, int is_signed, int upper, int width, int zero, int left, int prec) {
    char tmp[16]; int n = 0, neg = 0;
    const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    if (is_signed && (int32_t)v < 0) { neg = 1; v = (uint32_t)(-(int32_t)v); }
    do { tmp[n++] = digits[v % base]; v /= base; } while (v);
    while (n < prec) tmp[n++] = '0';
    int len = n + neg;
    if (!left && !zero) for (int i = len; i < width; i++) put(' ');
    if (neg) put('-');
    if (!left && zero) for (int i = len; i < width; i++) put('0');
    while (n) put(tmp[--n]);
    if (left) for (int i = len; i < width; i++) put(' ');
}

static void hle_printf(uint32_t fmt, int first_arg) {
    int arg = first_arg;
    for (;;) {
        char c = (char)RD8(fmt++);
        if (!c) break;
        if (c != '%') { put(c); continue; }
        int left = 0, zero = 0, width = 0, prec = -1;
        c = (char)RD8(fmt++);
        while (c == '-' || c == '0' || c == '+' || c == ' ' || c == '#') { if (c == '-') left = 1; if (c == '0') zero = 1; c = (char)RD8(fmt++); }
        if (c == '*') { width = (int)vararg(arg++); c = (char)RD8(fmt++); }
        while (c >= '0' && c <= '9') { width = width * 10 + (c - '0'); c = (char)RD8(fmt++); }
        if (c == '.') { prec = 0; c = (char)RD8(fmt++); while (c >= '0' && c <= '9') { prec = prec * 10 + (c - '0'); c = (char)RD8(fmt++); } }
        while (c == 'l' || c == 'h') c = (char)RD8(fmt++);
        switch (c) {
        case 'd': case 'i': out_num(vararg(arg++), 10, 1, 0, width, zero, left, prec); break;
        case 'u': out_num(vararg(arg++), 10, 0, 0, width, zero, left, prec); break;
        case 'x': out_num(vararg(arg++), 16, 0, 0, width, zero, left, prec); break;
        case 'X': out_num(vararg(arg++), 16, 0, 1, width, zero, left, prec); break;
        case 'o': out_num(vararg(arg++), 8, 0, 0, width, zero, left, prec); break;
        case 'p': out_num(vararg(arg++), 16, 0, 0, 8, 1, 0, -1); break;
        case 'c': {
            if (!left) for (int i = 1; i < width; i++) put(' ');
            put((char)vararg(arg++));
            if (left) for (int i = 1; i < width; i++) put(' ');
            break;
        }
        case 's': {
            uint32_t s = vararg(arg++);
            int len = 0;
            while (RD8(s + len) && (prec < 0 || len < prec)) len++;
            if (!left) for (int i = len; i < width; i++) put(' ');
            for (int i = 0; i < len; i++) put((char)RD8(s + i));
            if (left) for (int i = len; i < width; i++) put(' ');
            break;
        }
        case '%': put('%'); break;
        case 0: return;
        default: put('%'); put(c); break;
        }
    }
}

static uint32_t hle_strlen(uint32_t s) { uint32_t n = 0; while (RD8(s + n)) n++; return n; }

/* strtol/strtoul de la BIOS (atoi y atol la usan con base 10). Si end_ptr
 * no es 0 se escribe allí la dirección del primer carácter no usado. */
static uint32_t hle_strtol(uint32_t s, uint32_t end_ptr, int base) {
    uint32_t p = s, v = 0;
    int neg = 0, any = 0;
    while (RD8(p) == ' ' || (RD8(p) >= 9 && RD8(p) <= 13)) p++;
    if (RD8(p) == '-' || RD8(p) == '+') neg = RD8(p++) == '-';
    if ((base == 0 || base == 16) && RD8(p) == '0' && (RD8(p + 1) | 0x20) == 'x') { p += 2; base = 16; }
    else if (base == 0) base = RD8(p) == '0' ? 8 : 10;
    for (;;) {
        int c = RD8(p), d;
        if (c >= '0' && c <= '9') d = c - '0';
        else if ((c | 0x20) >= 'a' && (c | 0x20) <= 'z') d = (c | 0x20) - 'a' + 10;
        else break;
        if (d >= base) break;
        v = v * (uint32_t)base + (uint32_t)d;
        p++; any = 1;
    }
    if (end_ptr) WR32(end_ptr, any ? p : s);
    return neg ? (uint32_t)-(int32_t)v : v;
}

static void unimpl(int table, uint32_t fn) {
    if (!warned[table][fn & 0xFF]) {
        warned[table][fn & 0xFF] = 1;
        psx_log("[bios-hle] función %c0:%02X no implementada\n", "ABC"[table], fn);
    }
    R(2) = 0;
}

/* ===================================================================== kernel
 * Interrupciones y eventos como en el kernel de Sony. Con la BIOS original, la
 * IRQ entra en el manejador de 0x80000080, que recorre las cadenas de
 * SysEnqIntRP, entrega los eventos de los contadores (RCnt/VBlank), lee los
 * mandos y, si el juego lo pidió con HookEntryInt (B:19h), salta a su "salida
 * personalizada": así reciben sus IRQ libetc, libcd, libspu... Aquí ese
 * manejador está escrito en C. */
#define HLE_RET     0xFFFFFFE0u   /* retorno ficticio: fin de una función del juego llamada desde aquí */
#define HLE_STACK   0x8000DFF0u   /* pila del kernel para los manejadores (RAM del kernel, como la BIOS) */
#define EV_MAX      64
#define EV_DISABLED 0x1000u
#define EV_ENABLED  0x2000u
#define EV_READY    0x4000u
#define EvMdINTR    0x1000u       /* el evento llama a una función */
#define EvMdNOINTR  0x2000u       /* el evento queda "listo" para TestEvent/WaitEvent */

static struct { uint32_t cls, spec, mode, status, func; } ev[EV_MAX];
static uint32_t intr_chain[4];    /* cabezas de las cadenas de SysEnqIntRP (prioridad 0..3) */
static uint32_t custom_exit;      /* búfer de HookEntryInt (formato setjmp), 0 = salida normal */
static int rcnt_clear[4], pad_clear;
static uint32_t pad_buf[2], pad_len[2];
static int pad_started;
static int in_irq;
static jmp_buf rfe_jmp;

void bios_hle_reset(void) {
    memset(ev, 0, sizeof(ev));
    memset(intr_chain, 0, sizeof(intr_chain));
    custom_exit = 0;
    for (int n = 0; n < 4; n++) rcnt_clear[n] = 1;
    pad_clear = 1;
    pad_buf[0] = pad_buf[1] = pad_len[0] = pad_len[1] = 0;
    pad_started = 0;
    in_irq = 0;
    /* vector de excepciones como el de la BIOS: salta a su manejador en 0xC80 */
    WR32(0x80000080u, HLE_EXC_STUB0);
    WR32(0x80000084u, HLE_EXC_STUB1);
    WR32(0x80000088u, HLE_EXC_STUB2);
    WR32(0x8000008Cu, 0);
}

int bios_hle_busy(void) { return in_irq; }

static psx_fn guest_fn(uint32_t addr) {
    uint32_t phys = addr & 0x1FFFFFFF;
    return phys < 0x800000 ? psx_fn_lut[(phys & 0x1FFFFF) >> 2] : NULL;
}

/* Llama a una función del juego como lo haría la BIOS. Conserva todos los
 * registros del que llamó a la BIOS, que vuelve a ellos al terminar. */
static uint32_t call_guest(uint32_t fn, uint32_t a0) {
    uint32_t regs[32], hi = cpu.hi, lo = cpu.lo;
    memcpy(regs, cpu.r, sizeof(regs));
    R(4) = a0;
    R(31) = HLE_RET;
    psx_call(fn);
    uint32_t v = R(2);
    memcpy(cpu.r, regs, sizeof(regs));
    cpu.hi = hi; cpu.lo = lo;
    return v;
}

static int ev_index(uint32_t id) {
    uint32_t i = id & 0xFFFF;
    return ((id & 0xFFFF0000u) == 0xF1000000u && i < EV_MAX) ? (int)i : -1;
}

static void deliver_event(uint32_t cls, uint32_t spec) {
    for (int i = 0; i < EV_MAX; i++) {
        if (ev[i].status != EV_ENABLED || ev[i].cls != cls || ev[i].spec != spec) continue;
        if (ev[i].mode == EvMdNOINTR) ev[i].status = EV_READY;
        else if (ev[i].mode == EvMdINTR && ev[i].func) call_guest(ev[i].func, 0);
    }
}

/* Manejador del kernel para los contadores: RCnt0..2 (IRQ 4..6) y VBlank (IRQ 0) */
static void kernel_rcnt(void) {
    static const uint8_t irq[4] = { 4, 5, 6, 0 };
    for (int n = 0; n < 4; n++) {
        uint32_t bit = 1u << irq[n];
        if (!(hw_istat & hw_imask & bit)) continue;
        deliver_event(0xF2000000u + (uint32_t)n, 0x0002);
        if (rcnt_clear[n]) hw_istat &= ~bit;
    }
}

/* Manejador del kernel para los mandos (InitPad/StartPad): en cada VBlank deja
 * en el búfer del juego la respuesta del mando digital del puerto 1. */
static void kernel_pad(void) {
    if (!pad_started || !(hw_istat & hw_imask & 1u)) return;
    for (int p = 0; p < 2; p++) {
        uint32_t b = pad_buf[p];
        if (!b || pad_len[p] < 2) continue;
        if (p == 0 && pad_len[p] >= 4) {
            uint16_t keys = (uint16_t)~plat_input.buttons;   /* lógica invertida: 0 = pulsado */
            WR8(b, 0x00); WR8(b + 1, 0x41); WR8(b + 2, (uint8_t)keys); WR8(b + 3, (uint8_t)(keys >> 8));
        } else {
            WR8(b, 0xFF); WR8(b + 1, 0x00);   /* sin mando */
        }
    }
    if (pad_clear) hw_istat &= ~1u;
}

static void run_chain(int prio) {
    uint32_t h = intr_chain[prio];
    for (int guard = 0; h && guard < 64; guard++) {
        uint32_t next = RD32(h), second = RD32(h + 4), first = RD32(h + 8);
        if (first) {
            uint32_t v = call_guest(first, 0);
            if (v && second) call_guest(second, v);
        }
        h = next;
    }
}

/* Lo que hace la BIOS con una IRQ: cadenas de SysEnqIntRP con los manejadores
 * del kernel (contadores y mandos) y, si el juego la pidió con HookEntryInt,
 * la salida personalizada. Termina al volver o con ReturnFromException. */
static void irq_dispatch(void) {
    in_irq = 1;
    if (setjmp(rfe_jmp) == 0) {
        R(29) = HLE_STACK;
        for (int p = 0; p < 4; p++) {
            run_chain(p);
            if (p == 1) kernel_rcnt();
            if (p == 2) kernel_pad();
        }
        if (custom_exit) {
            /* Salida personalizada: "longjmp" al búfer de HookEntryInt con v0 = 1.
             * libetc la apunta justo después de su setjmp (a mitad de función):
             * eso lo ejecuta el intérprete hasta que llama a ReturnFromException. */
            uint32_t b = custom_exit;
            R(31) = RD32(b); R(29) = RD32(b + 4); R(30) = RD32(b + 8);
            for (int k = 0; k < 8; k++) R(16 + k) = RD32(b + 12 + 4 * k);
            R(28) = RD32(b + 44);
            R(2) = 1;
            uint32_t pc = R(31);
            psx_fn f = guest_fn(pc);
            if (f) f(); else interp_run(pc, HLE_RET);
        }
    }
    in_irq = 0;
}

/* Entrada de una interrupción (llamado desde psx_events si no hay manejador
 * propio del juego en 0x80000080). Al volver, los registros quedan como
 * estaban: el código interrumpido sigue en epc sin notar nada. */
void bios_hle_interrupt(uint32_t epc) {
    uint32_t regs[32], hi = cpu.hi, lo = cpu.lo, sr = cpu.cop0[12];
    memcpy(regs, cpu.r, sizeof(regs));
    cpu.cop0[13] = (cpu.cop0[13] & ~0x7Cu) | 0x400u;    /* causa: interrupción (IP2) */
    cpu.cop0[14] = epc;
    cpu.cop0[12] = (sr & ~0x3Fu) | ((sr << 2) & 0x3Fu); /* modo kernel, IRQ desactivadas */
    irq_dispatch();
    memcpy(cpu.r, regs, sizeof(regs));
    cpu.hi = hi; cpu.lo = lo;
    cpu.cop0[12] = (cpu.cop0[12] & ~0x3Fu) | (sr & 0x3Fu);   /* RFE */
}

/* Manejador de excepciones de la BIOS (0xC80). Llega aquí el manejador propio
 * del juego cuando le pasa una excepción a la BIOS, saltando a la copia que
 * guardó de las instrucciones originales de 0x80. Atiende IRQ y syscalls y
 * vuelve a EPC con RFE, como ReturnFromException. */
void bios_hle_exception(void) {
    uint32_t regs[32], hi = cpu.hi, lo = cpu.lo;
    memcpy(regs, cpu.r, sizeof(regs));
    uint32_t code = (cpu.cop0[13] >> 2) & 0x1F;
    if (code == 0) {
        if (!in_irq) irq_dispatch();
    } else if (code == 8) {
        /* SR ya está "empujado" por la excepción: se cambia IEp, que RFE pasa a IEc */
        uint32_t sr = cpu.cop0[12];
        if (regs[4] == 1) { regs[2] = (sr & 0x404) == 0x404; cpu.cop0[12] = sr & ~0x404u; }   /* EnterCriticalSection */
        else if (regs[4] == 2) cpu.cop0[12] = sr | 0x404u;                                    /* ExitCriticalSection */
    }
    memcpy(cpu.r, regs, sizeof(regs));
    cpu.hi = hi; cpu.lo = lo;
    psx_exception_return();
}

/* Memory card por la BIOS (_card_read/_card_write/_card_info): se hace al
 * momento y se avisa con los eventos HwCARD y SwCARD, como el kernel. */
#define HwCARD     0xF0000011u
#define SwCARD     0xF4000001u
#define EvSpIOE    0x0004u
#define EvSpTIMOUT 0x0100u
#define EvSpERROR  0x8000u

static int card_slot(uint32_t port) { return (port & 0x0F) ? -1 : (int)((port >> 4) & 1); }

static void card_done(uint32_t spec) {
    deliver_event(HwCARD, EvSpIOE);
    deliver_event(SwCARD, spec);
}

static void card_rw(int write) {
    int s = card_slot(R(4));
    uint32_t sector = R(5), addr = R(6);
    uint8_t buf[128];
    if (s < 0 || sector >= 1024) { card_done(s < 0 ? EvSpTIMOUT : EvSpERROR); R(2) = 1; return; }
    if (write) for (int k = 0; k < 128; k++) buf[k] = RD8(addr + k);
    memcard_sector(s, sector, buf, write);
    if (!write) for (int k = 0; k < 128; k++) WR8(addr + k, buf[k]);
    card_done(EvSpIOE);
    R(2) = 1;
}

/* WaitEvent: deja correr el tiempo (VBlank, CD, timers...) hasta que el evento esté listo */
static void wait_event(void) {
    int i = ev_index(R(4));
    R(2) = 0;
    if (i < 0 || (ev[i].status != EV_ENABLED && ev[i].status != EV_READY)) return;
    uint32_t ret = R(31);
    while (ev[i].status != EV_READY) {
        if (in_irq) return;   /* dentro de una IRQ nunca llegaría: no colgarse */
        if (cpu.cycles < cpu.next_event) cpu.cycles = cpu.next_event;
        psx_events(ret);
        if (ev[i].status != EV_ENABLED && ev[i].status != EV_READY) return;
    }
    ev[i].status = EV_ENABLED;
    R(2) = 1;
}

void bios_hle_call(uint32_t vector, uint32_t fn) {
    fn &= 0xFF;
    if (vector == 0xA0) {
        switch (fn) {
        case 0x06: case 0xA0: psx_exit((int)R(4)); return;                   /* exit */
        case 0x13: {                                                          /* setjmp(buf) */
            uint32_t b = R(4);
            WR32(b, R(31)); WR32(b + 4, R(29)); WR32(b + 8, R(30));
            for (int k = 0; k < 8; k++) WR32(b + 12 + 4 * k, R(16 + k));
            WR32(b + 44, R(28));
            R(2) = 0;
            return;
        }
        case 0x0C: case 0x0D: R(2) = hle_strtol(R(4), R(5), (int)R(6)); return; /* strtoul, strtol */
        case 0x0E: case 0x0F: R(2) = (int32_t)R(4) < 0 ? (uint32_t)-(int32_t)R(4) : R(4); return; /* abs, labs */
        case 0x10: case 0x11: R(2) = hle_strtol(R(4), 0, 10); return;      /* atoi, atol */
        case 0x15: { uint32_t d = R(4), s = R(5); uint32_t e = d + hle_strlen(d); uint8_t c; do { c = RD8(s++); WR8(e++, c); } while (c); R(2) = d; return; } /* strcat */
        case 0x17: { uint32_t a = R(4), b = R(5); int r = 0; for (;;) { int x = RD8(a++), y = RD8(b++); if (x != y) { r = x - y; break; } if (!x) break; } R(2) = (uint32_t)r; return; } /* strcmp */
        case 0x18: { uint32_t a = R(4), b = R(5), n = R(6); int r = 0; while (n--) { int x = RD8(a++), y = RD8(b++); if (x != y) { r = x - y; break; } if (!x) break; } R(2) = (uint32_t)r; return; } /* strncmp */
        case 0x19: { uint32_t d = R(4), s = R(5); uint8_t c; do { c = RD8(s++); WR8(d++, c); } while (c); R(2) = R(4); return; } /* strcpy */
        case 0x1A: { uint32_t d = R(4), s = R(5), n = R(6); while (n--) { uint8_t c = RD8(s); WR8(d++, c); if (c) s++; } R(2) = R(4); return; } /* strncpy */
        case 0x1B: R(2) = hle_strlen(R(4)); return;                           /* strlen */
        case 0x16: { uint32_t d = R(4), s = R(5), n = R(6); uint32_t e = d + hle_strlen(d); uint8_t c;   /* strncat */
                     while (n-- && (c = RD8(s++))) { WR8(e++, c); }
                     WR8(e, 0); R(2) = d; return; }
        case 0x1C: case 0x1E: { uint32_t s = R(4); uint8_t ch = (uint8_t)R(5), c; R(2) = 0;               /* index, strchr */
                     do { c = RD8(s); if (c == ch) { R(2) = s; break; } s++; } while (c); return; }
        case 0x1D: case 0x1F: { uint32_t s = R(4); uint8_t ch = (uint8_t)R(5), c; R(2) = 0;               /* rindex, strrchr */
                     do { c = RD8(s); if (c == ch) R(2) = s; s++; } while (c); return; }
        case 0x24: { uint32_t s = R(4), sub = R(5), n = hle_strlen(sub); R(2) = 0;                        /* strstr */
                     for (; RD8(s) || !n; s++) { uint32_t k = 0; while (k < n && RD8(s + k) == RD8(sub + k)) k++;
                                                 if (k == n) { R(2) = s; break; } } return; }
        case 0x25: { uint32_t c = R(4); R(2) = (c >= 'a' && c <= 'z') ? c - 32 : c; return; } /* toupper */
        case 0x26: { uint32_t c = R(4); R(2) = (c >= 'A' && c <= 'Z') ? c + 32 : c; return; } /* tolower */
        case 0x27: { uint32_t s = R(4), d = R(5), n = R(6); while (n--) WR8(d++, RD8(s++)); return; } /* bcopy(src, dst, n) */
        case 0x28: { uint32_t d = R(4), n = R(5); while (n--) WR8(d++, 0); R(2) = R(4); return; } /* bzero */
        case 0x29: case 0x2D: { uint32_t a = R(4), b = R(5), n = R(6); int r = 0;                         /* bcmp, memcmp */
                     while (n--) { int x = RD8(a++), y = RD8(b++); if (x != y) { r = x - y; break; } } R(2) = (uint32_t)r; return; }
        case 0x2E: { uint32_t s = R(4), n = R(6); uint8_t ch = (uint8_t)R(5); R(2) = 0;                   /* memchr */
                     while (n--) { if (RD8(s) == ch) { R(2) = s; break; } s++; } return; }
        case 0x2A: { uint32_t d = R(4), s = R(5), n = R(6); while (n--) WR8(d++, RD8(s++)); R(2) = R(4); return; } /* memcpy */
        case 0x2B: { uint32_t d = R(4), v = R(5), n = R(6); while (n--) WR8(d++, v); R(2) = R(4); return; } /* memset */
        case 0x2C: { uint32_t d = R(4), s = R(5), n = R(6); if (d < s) while (n--) WR8(d++, RD8(s++)); else { d += n; s += n; while (n--) WR8(--d, RD8(--s)); } R(2) = R(4); return; } /* memmove */
        case 0x2F: rand_seed = rand_seed * 1103515245u + 12345u; R(2) = (rand_seed >> 16) & 0x7FFF; return; /* rand */
        case 0x30: rand_seed = R(4); return;                                  /* srand */
        case 0x33: {                                                          /* malloc */
            uint32_t n = (R(4) + 7) & ~7u;
            if (heap_ptr && heap_ptr + n <= heap_end) { R(2) = heap_ptr; heap_ptr += n; } else R(2) = 0;
            return;
        }
        case 0x34: return;                                                    /* free */
        case 0x39: heap_ptr = (R(4) + 7) & ~7u; heap_end = R(4) + R(5); return; /* InitHeap */
        case 0x3C: put((char)R(4)); R(2) = R(4); return;                      /* putchar */
        case 0x3E: { uint32_t s = R(4); uint8_t c; while ((c = RD8(s++))) put(c); put('\n'); return; } /* puts */
        case 0x3F: hle_printf(R(4), 0); return;                               /* printf */
        case 0x44: case 0x96: case 0x97: R(2) = 0; return;                    /* FlushCache, AddCDROMDevice... */
        case 0x49: return;                                                    /* GPU_cw / sin efecto */
        case 0x72: case 0x78: case 0x7C: case 0x95: R(2) = 0; return;         /* CdRemove, CdAsync... */
        case 0x9F: case 0xA1: case 0xA2: R(2) = 0; return;                    /* SetMemSize, SystemError... */
        case 0xAB: card_done(card_slot(R(4)) < 0 ? EvSpTIMOUT : EvSpIOE); R(2) = 1; return; /* _card_info */
        case 0xAC: card_done(card_slot(R(4)) < 0 ? EvSpTIMOUT : EvSpIOE); R(2) = 1; return; /* _card_load */
        default: unimpl(0, fn); return;
        }
    }
    if (vector == 0xB0) {
        switch (fn) {
        case 0x07: deliver_event(R(4), R(5)); R(2) = 0; return;              /* DeliverEvent(class, spec) */
        case 0x08:                                                            /* OpenEvent(class, spec, mode, func) */
            R(2) = 0xFFFFFFFFu;
            for (int i = 0; i < EV_MAX; i++) {
                if (ev[i].status) continue;
                ev[i].cls = R(4); ev[i].spec = R(5); ev[i].mode = R(6); ev[i].func = R(7);
                ev[i].status = EV_DISABLED;
                R(2) = 0xF1000000u | (uint32_t)i;
                return;
            }
            psx_log("[bios-hle] OpenEvent: no quedan eventos libres\n");
            return;
        case 0x09: { int i = ev_index(R(4)); if (i >= 0) ev[i].status = 0; R(2) = 1; return; }                       /* CloseEvent */
        case 0x0A: wait_event(); return;                                                                              /* WaitEvent */
        case 0x0B: { int i = ev_index(R(4)); R(2) = 0; if (i >= 0 && ev[i].status == EV_READY) { ev[i].status = EV_ENABLED; R(2) = 1; } return; } /* TestEvent */
        case 0x0C: { int i = ev_index(R(4)); if (i >= 0 && ev[i].status) ev[i].status = EV_ENABLED; R(2) = 1; return; }  /* EnableEvent */
        case 0x0D: { int i = ev_index(R(4)); if (i >= 0 && ev[i].status) ev[i].status = EV_DISABLED; R(2) = 1; return; } /* DisableEvent */
        case 0x12:                                                            /* InitPad(buf1, siz1, buf2, siz2) */
            pad_buf[0] = R(4); pad_len[0] = R(5); pad_buf[1] = R(6); pad_len[1] = R(7);
            R(2) = 2;
            return;
        case 0x13: pad_started = 1; pad_clear = 1; hw_imask |= 1u; cpu.next_event = cpu.cycles; R(2) = 1; return; /* StartPad */
        case 0x14: pad_started = 0; R(2) = 1; return;                         /* StopPad */
        case 0x15: case 0x16: R(2) = 1; return;                               /* OutdatedPad... */
        case 0x17: if (in_irq) longjmp(rfe_jmp, 1); R(2) = 0; return;         /* ReturnFromException */
        case 0x18: custom_exit = 0; return;                                   /* SetDefaultExitFromException */
        case 0x19: custom_exit = R(4); return;                                /* SetCustomExitFromException (HookEntryInt) */
        case 0x20: {                                                          /* UnDeliverEvent(class, spec) */
            for (int i = 0; i < EV_MAX; i++)
                if (ev[i].status == EV_READY && ev[i].mode == EvMdNOINTR && ev[i].cls == R(4) && ev[i].spec == R(5))
                    ev[i].status = EV_ENABLED;
            return;
        }
        case 0x3D: put((char)R(4)); R(2) = R(4); return;                      /* putchar */
        case 0x3F: { uint32_t s = R(4); uint8_t c; while ((c = RD8(s++))) put(c); put('\n'); return; } /* puts */
        case 0x47: R(2) = 1; return;                                          /* AddDevice */
        case 0x4A: case 0x4B: case 0x4C: R(2) = 1; return;                    /* InitCard, StartCard, StopCard */
        case 0x4D: card_done(card_slot(R(4)) < 0 ? EvSpTIMOUT : EvSpIOE); R(2) = 1; return; /* _card_info */
        case 0x4E: card_rw(1); return;                                        /* _card_write(port, sector, src) */
        case 0x4F: card_rw(0); return;                                        /* _card_read(port, sector, dst) */
        case 0x50: return;                                                    /* allow_new_card */
        case 0x5C: case 0x5D: R(2) = 1; return;                               /* get/wait_card_status: lista */
        case 0x56: case 0x57: R(2) = 0; return;                               /* GetC0Table / GetB0Table */
        case 0x5B: pad_clear = R(4) != 0; return;                             /* ChangeClearPad(flag) */
        default: unimpl(1, fn); return;
        }
    }
    if (vector == 0xC0) {
        switch (fn) {
        case 0x02: {                              /* SysEnqIntRP(prio, struc): al principio de la cadena */
            uint32_t p = R(4) & 3, h = R(5);
            for (uint32_t x = intr_chain[p]; x; x = RD32(x)) if (x == h) { R(2) = 1; return; }
            WR32(h, intr_chain[p]);
            intr_chain[p] = h;
            R(2) = 1;
            return;
        }
        case 0x03: {                              /* SysDeqIntRP(prio, struc) */
            uint32_t p = R(4) & 3, h = R(5);
            if (intr_chain[p] == h) intr_chain[p] = RD32(h);
            else for (uint32_t x = intr_chain[p]; x; x = RD32(x)) if (RD32(x) == h) { WR32(x, RD32(h)); break; }
            R(2) = 1;
            return;
        }
        case 0x0A: {                              /* ChangeClearRCnt(t, flag): devuelve el anterior */
            uint32_t n = R(4);
            R(2) = 0;
            if (n < 4) { R(2) = (uint32_t)rcnt_clear[n]; rcnt_clear[n] = R(5) != 0; }
            return;
        }
        default: unimpl(2, fn); return;
        }
    }
}
