/*
 * PSX2XBOX — runtime para ejecutar código de PlayStation recompilado a C.
 *
 * Este archivo lo incluyen tanto el runtime como el código generado.
 * Contiene: estado de la CPU, acceso rápido a memoria (tabla de páginas),
 * macros que usa el código recompilado y la interfaz con el hardware emulado.
 */
#ifndef PSXRT_H
#define PSXRT_H

#include <stdint.h>
#include <string.h>

#if defined(__GNUC__) || defined(__clang__)
#define LIKELY(x)   __builtin_expect(!!(x), 1)
#define UNLIKELY(x) __builtin_expect(!!(x), 0)
#else
#define LIKELY(x) (x)
#define UNLIKELY(x) (x)
#endif

/* ------------------------------------------------------------ estado CPU */
typedef struct {
    uint32_t r[32];        /* registros de propósito general */
    uint32_t hi, lo;       /* resultado de mult/div */
    uint32_t cop0[32];     /* coprocesador del sistema (SR=12, CAUSE=13, EPC=14) */
    uint64_t cycles;       /* ciclos emulados desde el arranque */
    uint64_t next_event;   /* ciclo en que hay que atender el próximo evento */
} psx_cpu_t;

extern psx_cpu_t cpu;
#define R(n) cpu.r[n]

/* Ciclos por instrucción (aproximación: el R3000A más esperas de memoria) */
#ifndef PSX_CPI
#define PSX_CPI 2
#endif
#define CYC(n) (cpu.cycles += (uint64_t)(n) * PSX_CPI)
#define CHECK_EVENTS(next) do { if (UNLIKELY(cpu.cycles >= cpu.next_event)) psx_events(next); } while (0)

/* --------------------------------------------------------------- memoria
 * Dirección física = virtual & 0x1FFFFFFF (KUSEG/KSEG0/KSEG1).
 * mem_rpage/mem_wpage apuntan a la memoria del host para RAM, scratchpad y
 * BIOS; NULL significa "ruta lenta" (I/O, código protegido, caché aislada). */
#define PSX_PAGE_SHIFT 12
#define PSX_PAGE_COUNT (0x20000000u >> PSX_PAGE_SHIFT)
extern uint8_t *mem_rpage[PSX_PAGE_COUNT];
extern uint8_t **mem_wpage;
extern uint8_t psx_ram[0x200000];

uint32_t mem_slow_r8(uint32_t a);
uint32_t mem_slow_r16(uint32_t a);
uint32_t mem_slow_r32(uint32_t a);
void mem_slow_w8(uint32_t a, uint32_t v);
void mem_slow_w16(uint32_t a, uint32_t v);
void mem_slow_w32(uint32_t a, uint32_t v);

static inline uint32_t RD8(uint32_t a) {
    uint8_t *p = mem_rpage[(a & 0x1FFFFFFF) >> PSX_PAGE_SHIFT];
    if (LIKELY(p && a < 0xC0000000u)) return p[a & 0xFFF];
    return mem_slow_r8(a);
}
static inline uint32_t RD16(uint32_t a) {
    uint8_t *p = mem_rpage[(a & 0x1FFFFFFF) >> PSX_PAGE_SHIFT];
    if (LIKELY(p && a < 0xC0000000u)) { uint16_t v; memcpy(&v, p + (a & 0xFFF), 2); return v; }
    return mem_slow_r16(a);
}
static inline uint32_t RD32(uint32_t a) {
    uint8_t *p = mem_rpage[(a & 0x1FFFFFFF) >> PSX_PAGE_SHIFT];
    if (LIKELY(p && a < 0xC0000000u)) { uint32_t v; memcpy(&v, p + (a & 0xFFF), 4); return v; }
    return mem_slow_r32(a);
}
static inline void WR8(uint32_t a, uint32_t v) {
    uint8_t *p = mem_wpage[(a & 0x1FFFFFFF) >> PSX_PAGE_SHIFT];
    if (LIKELY(p && a < 0xC0000000u)) { p[a & 0xFFF] = (uint8_t)v; return; }
    mem_slow_w8(a, v);
}
static inline void WR16(uint32_t a, uint32_t v) {
    uint8_t *p = mem_wpage[(a & 0x1FFFFFFF) >> PSX_PAGE_SHIFT];
    if (LIKELY(p && a < 0xC0000000u)) { uint16_t x = (uint16_t)v; memcpy(p + (a & 0xFFF), &x, 2); return; }
    mem_slow_w16(a, v);
}
static inline void WR32(uint32_t a, uint32_t v) {
    uint8_t *p = mem_wpage[(a & 0x1FFFFFFF) >> PSX_PAGE_SHIFT];
    if (LIKELY(p && a < 0xC0000000u)) { memcpy(p + (a & 0xFFF), &v, 4); return; }
    mem_slow_w32(a, v);
}

/* Cargas/almacenamientos desalineados (little endian) */
static inline uint32_t psx_lwl(uint32_t old, uint32_t a) {
    uint32_t w = RD32(a & ~3u), sh = (a & 3) * 8;
    return (old & (0x00FFFFFFu >> sh)) | (w << (24 - sh));
}
static inline uint32_t psx_lwr(uint32_t old, uint32_t a) {
    uint32_t w = RD32(a & ~3u), sh = (a & 3) * 8;
    uint32_t keep = (sh == 0) ? 0 : (0xFFFFFFFFu << (32 - sh));
    return (old & keep) | (w >> sh);
}
static inline void psx_swl(uint32_t a, uint32_t v) {
    uint32_t al = a & ~3u, sh = (a & 3) * 8, w = RD32(al);
    uint32_t keep = (sh == 24) ? 0 : (0xFFFFFF00u << sh);
    WR32(al, (w & keep) | (v >> (24 - sh)));
}
static inline void psx_swr(uint32_t a, uint32_t v) {
    uint32_t al = a & ~3u, sh = (a & 3) * 8, w = RD32(al);
    uint32_t keep = (sh == 0) ? 0 : (0xFFFFFFFFu >> (32 - sh));
    WR32(al, (w & keep) | (v << sh));
}

/* Multiplicación y división con el comportamiento exacto del R3000A */
static inline void psx_mult(uint32_t a, uint32_t b) {
    int64_t p = (int64_t)(int32_t)a * (int64_t)(int32_t)b;
    cpu.lo = (uint32_t)p; cpu.hi = (uint32_t)((uint64_t)p >> 32);
}
static inline void psx_multu(uint32_t a, uint32_t b) {
    uint64_t p = (uint64_t)a * b;
    cpu.lo = (uint32_t)p; cpu.hi = (uint32_t)(p >> 32);
}
static inline void psx_div(uint32_t a, uint32_t b) {
    int32_t n = (int32_t)a, d = (int32_t)b;
    if (d == 0) { cpu.hi = a; cpu.lo = (n >= 0) ? 0xFFFFFFFFu : 1u; }
    else if (a == 0x80000000u && d == -1) { cpu.lo = 0x80000000u; cpu.hi = 0; }
    else { cpu.lo = (uint32_t)(n / d); cpu.hi = (uint32_t)(n % d); }
}
static inline void psx_divu(uint32_t a, uint32_t b) {
    if (b == 0) { cpu.lo = 0xFFFFFFFFu; cpu.hi = a; }
    else { cpu.lo = a / b; cpu.hi = a % b; }
}

/* ------------------------------------------------------ funciones/llamadas */
typedef void (*psx_fn)(void);
typedef struct { uint32_t entry, start, end; psx_fn fn; } psx_func_entry;
typedef struct { uint32_t pc, gp, text_addr, text_size, bss_addr, bss_size, sp; } psx_exe_info;

extern const psx_func_entry psx_func_table[];
extern const int psx_func_count;
extern const psx_exe_info psx_exe;
extern const unsigned char psx_exe_body[];
extern const char psx_game_id[];
extern psx_fn *psx_fn_lut;   /* (dirección física de RAM >> 2) -> función */

void psx_call(uint32_t addr);                 /* llamada dinámica (tabla o intérprete) */
void psx_jump(uint32_t addr, uint32_t ret);   /* salto sin retorno: seguir hasta volver a `ret` */
#define CALLF(f, addr) do { if (LIKELY(psx_fn_lut[((addr) & 0x1FFFFF) >> 2] == (f))) (f)(); else psx_call(addr); } while (0)

/* CPU / sistema */
void psx_events(uint32_t next_pc);
uint32_t psx_mfc0(int reg);
void psx_mtc0(int reg, uint32_t v);
void psx_rfe(void);
void psx_syscall(uint32_t pc);
void psx_break(uint32_t pc);
void psx_invalid(uint32_t pc, uint32_t word);
void interp_run(uint32_t pc, uint32_t stop);
void psx_invalidate_code(uint32_t phys);

/* GTE */
uint32_t gte_read_data(int reg);
uint32_t gte_read_ctrl(int reg);
void gte_write_data(int reg, uint32_t v);
void gte_write_ctrl(int reg, uint32_t v);
void gte_command(uint32_t cmd);

/* GPU */
extern uint16_t gpu_vram[512 * 1024];   /* solo en el build de PC (gpu_soft.c); en el Xbox la VRAM la maneja gpu_nv2a.c */
void gpu_reset(void);
void gpu_write_gp0(uint32_t v);
void gpu_write_gp1(uint32_t v);
uint32_t gpu_read(void);
uint32_t gpu_status(void);
typedef struct { int x, y, w, h, rgb24, enabled, pal; } gpu_display_t;
void gpu_get_display(gpu_display_t *d);

/* Hardware: interrupciones, DMA, timers, mando, SPU, CD */
#define IRQ_VBLANK 0
#define IRQ_GPU    1
#define IRQ_CDROM  2
#define IRQ_DMA    3
#define IRQ_TMR0   4
#define IRQ_TMR1   5
#define IRQ_TMR2   6
#define IRQ_PAD    7
#define IRQ_SPU    9
void hw_reset(void);
void hw_irq(int n);
uint32_t hw_read(uint32_t phys, int size);
void hw_write(uint32_t phys, uint32_t v, int size);
void hw_schedule(void);
extern uint32_t hw_istat, hw_imask;

/* CD-ROM (cdrom.c): lee disco.bin de la carpeta del juego */
void cdrom_reset(void);
void cdrom_tick(void);
uint8_t cdrom_read(uint32_t reg);
void cdrom_write(uint32_t reg, uint8_t v);
uint32_t cdrom_dma_word(void);
extern uint64_t cdrom_next_event;

/* MDEC (mdec.c): descompresor de los vídeos STR */
void mdec_reset(void);
void mdec_write_cmd(uint32_t v);     /* 1F801820h y DMA0 */
void mdec_write_ctrl(uint32_t v);    /* 1F801824h */
uint32_t mdec_read_data(void);       /* 1F801820h y DMA1 */
uint32_t mdec_status(void);          /* 1F801824h */
int mdec_out_ready(void);

/* BIOS en alto nivel (HLE) */
extern int bios_hle_enabled;
void bios_hle_call(uint32_t vector, uint32_t fn);
int bios_hle_is_vector(uint32_t addr);
void bios_hle_reset(void);
void bios_hle_interrupt(uint32_t epc);   /* IRQ sin manejador en 0x80000080: kernel HLE */
void bios_hle_exception(void);           /* manejador de la BIOS en 0xC80 (llamado por el del juego) */
int bios_hle_busy(void);                 /* dentro del despacho de una IRQ: no anidar */
void psx_exception_return(void);         /* RFE y vuelta a EPC de la excepción en curso */
/* En 0x80 la BIOS deja "lui k0,0 / addiu k0,k0,0C80h / jr k0 / nop" */
#define HLE_EXC_HANDLER 0x00000C80u
#define HLE_EXC_STUB0   0x3C1A0000u
#define HLE_EXC_STUB1   0x275A0C80u
#define HLE_EXC_STUB2   0x03400008u

/* Arranque y salida */
int psx_run(void);
void psx_exit(int code);
void mem_init(void);
void mem_protect_code(void);
void psx_log(const char *fmt, ...);

/* Plataforma (host o Xbox) */
/* Botones físicos del mando del Xbox (bits de plat_input.raw) */
enum {
    XB_A, XB_B, XB_X, XB_Y, XB_BLACK, XB_WHITE, XB_LT, XB_RT, XB_START, XB_BACK,
    XB_LTHUMB, XB_RTHUMB, XB_DUP, XB_DDOWN, XB_DLEFT, XB_DRIGHT,
    XB_LS_UP, XB_LS_DOWN, XB_LS_LEFT, XB_LS_RIGHT, XB_RS_UP, XB_RS_DOWN, XB_RS_LEFT, XB_RS_RIGHT,
    XB_COUNT
};
typedef struct {
    uint32_t raw;       /* estado del mando del Xbox (1 = pulsado) */
    uint16_t buttons;   /* botones de PS1 tras aplicar controles.ini (1 = pulsado) */
    int quit;
} plat_input_t;
#define PAD_SELECT 0x0001
#define PAD_L3     0x0002
#define PAD_R3     0x0004
#define PAD_START  0x0008
#define PAD_UP     0x0010
#define PAD_RIGHT  0x0020
#define PAD_DOWN   0x0040
#define PAD_LEFT   0x0080
#define PAD_L2     0x0100
#define PAD_R2     0x0200
#define PAD_L1     0x0400
#define PAD_R1     0x0800
#define PAD_TRI    0x1000
#define PAD_CIRCLE 0x2000
#define PAD_CROSS  0x4000
#define PAD_SQUARE 0x8000
extern plat_input_t plat_input;
void plat_init(void);
void plat_frame(void);           /* llamado en cada VBlank: presenta imagen, lee mando, sincroniza */
void plat_putchar(int c);        /* salida de texto de la BIOS (printf) */
void plat_shutdown(int code);
const char *plat_data_path(const char *name, char *buf, int size);  /* ruta junto al ejecutable */

/* Configuración por juego (controles.ini) y memory cards en disco */
void psx_config_load(void);
void psx_pad_update(void);       /* convierte plat_input.raw -> plat_input.buttons */
uint8_t memcard_exchange(int slot, int first, uint8_t tx, int *more);
int memcard_sector(int slot, uint32_t sector, uint8_t *buf, int write);   /* 128 bytes (BIOS HLE) */
void psx_memcard_flush(void);

#endif
