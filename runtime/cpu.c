/* CPU: despacho de llamadas, intérprete de respaldo, COP0, excepciones y arranque. */
#include "psxrt.h"
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

psx_cpu_t cpu;
psx_fn *psx_fn_lut;
int psx_force_interp;   /* pruebas: ejecutar todo con el intérprete */
static jmp_buf exit_jmp;
static int exit_code;
static int exc_depth;    /* excepciones en curso (manejador del juego), pueden anidarse */
#define EXC_MAX 8
static jmp_buf exc_jmp[EXC_MAX];  /* vuelta de cada nivel: RFE de la BIOS HLE */

/* Lista de funciones por página de RAM (para invalidar código rápido) */
static int *page_funcs[512];
static int page_nfuncs[512];

static void build_tables(void) {
    psx_fn_lut = (psx_fn *)calloc(0x200000 / 4, sizeof(psx_fn));
    for (int i = 0; i < psx_func_count; i++) {
        const psx_func_entry *f = &psx_func_table[i];
        if (!psx_force_interp) psx_fn_lut[(f->entry & 0x1FFFFF) >> 2] = f->fn;
        uint32_t s = (f->start & 0x1FFFFF) >> 12, e = ((f->end - 1) & 0x1FFFFF) >> 12;
        for (uint32_t p = s; p <= e && p < 512; p++) {
            page_funcs[p] = (int *)realloc(page_funcs[p], sizeof(int) * (page_nfuncs[p] + 1));
            page_funcs[p][page_nfuncs[p]++] = i;
        }
    }
}

void psx_invalidate_code(uint32_t phys) {
    uint32_t p = phys >> 12;
    uint32_t a = phys | 0x80000000u;
    for (int k = 0; k < page_nfuncs[p]; k++) {
        const psx_func_entry *f = &psx_func_table[page_funcs[p][k]];
        uint32_t s = f->start | 0x80000000u, e = f->end | 0x80000000u;
        if (a >= s && a < e && psx_fn_lut[(f->entry & 0x1FFFFF) >> 2] == f->fn) {
            psx_fn_lut[(f->entry & 0x1FFFFF) >> 2] = NULL;
            psx_log("[runtime] código modificado en %08X: función %08X pasa al intérprete\n", a, f->entry);
        }
    }
}

/* -------------------------------------------------------------- llamadas */
void psx_call(uint32_t addr) {
    uint32_t phys = addr & 0x1FFFFFFF;
    if (bios_hle_enabled && bios_hle_is_vector(addr)) {
        bios_hle_call(phys, R(9));
        return;
    }
    if (bios_hle_enabled && phys == HLE_EXC_HANDLER) { bios_hle_exception(); return; }
    if (phys < 0x800000) {
        psx_fn f = psx_fn_lut[(phys & 0x1FFFFF) >> 2];
        if (f) { f(); return; }
    }
    interp_run(addr, R(31));
}

/* Salto (no llamada) a una dirección que el código recompilado no conoce: un
 * `jr` a un destino sin etiqueta o un salto fuera de la función. La ejecución
 * sigue allí hasta que la función recompilada habría vuelto a su llamador:
 * `ret` es R(31) a la entrada de esa función. No vale el R(31) actual, que tras
 * una llamada interna apunta dentro de la función y cortaría la ejecución
 * antes del epílogo (sin restaurar sp ni los registros s0-s7). */
void psx_jump(uint32_t addr, uint32_t ret) {
    uint32_t phys = addr & 0x1FFFFFFF;
    if (bios_hle_enabled && (bios_hle_is_vector(addr) || phys == HLE_EXC_HANDLER)) { psx_call(addr); return; }
    if (phys < 0x800000 && psx_fn_lut[(phys & 0x1FFFFF) >> 2]) { psx_call(addr); return; }   /* salto de cola */
    interp_run(addr, ret);
}

/* ------------------------------------------------------------------ COP0 */
extern void mem_set_cache_isolated(int iso);

uint32_t psx_mfc0(int reg) {
    if (reg == 13) {  /* CAUSE: reflejar interrupción pendiente en IP2 */
        uint32_t c = cpu.cop0[13] & ~0x400u;
        if (hw_istat & hw_imask) c |= 0x400u;
        return c;
    }
    return cpu.cop0[reg];
}

void psx_mtc0(int reg, uint32_t v) {
    if (reg == 12) {
        uint32_t old = cpu.cop0[12];
        cpu.cop0[12] = v;
        if ((old ^ v) & 0x10000) mem_set_cache_isolated((v >> 16) & 1);
        cpu.next_event = cpu.cycles;   /* revisar IRQs pendientes (IEc o máscara pueden haber cambiado) */
        return;
    }
    if (reg == 13) {   /* solo IP0/IP1 (interrupciones por software) son escribibles */
        cpu.cop0[13] = (cpu.cop0[13] & ~0x300u) | (v & 0x300u);
        cpu.next_event = cpu.cycles;
        return;
    }
    cpu.cop0[reg] = v;
}

void psx_rfe(void) {
    uint32_t sr = cpu.cop0[12];
    cpu.cop0[12] = (sr & ~0x0Fu) | ((sr >> 2) & 0x0Fu);
}

/* Ejecuta el manejador de excepciones del juego hasta que vuelva a EPC (con
 * jr + rfe) o hasta que la BIOS HLE haga su ReturnFromException. Puede
 * anidarse: un manejador que reactiva las IRQ recibe otra excepción. */
static void run_exception(int code, uint32_t epc) {
    if (exc_depth >= EXC_MAX) return;
    uint32_t sr = cpu.cop0[12];
    cpu.cop0[13] = (cpu.cop0[13] & ~0x7Cu) | ((uint32_t)code << 2);
    cpu.cop0[14] = epc;
    cpu.cop0[12] = (sr & ~0x3Fu) | ((sr << 2) & 0x3Fu);
    uint32_t handler = (sr & (1u << 22)) ? 0xBFC00180u : 0x80000080u;
    int level = exc_depth++;
    if (setjmp(exc_jmp[level]) == 0) {
        psx_fn f = NULL;
        if ((handler & 0x1FFFFFFF) < 0x800000) f = psx_fn_lut[(handler & 0x1FFFFF) >> 2];
        if (f) f(); else interp_run(handler, epc);
    }
    exc_depth = level;
}

/* RFE y vuelta al punto donde ocurrió la excepción en curso (la usa el
 * manejador de la BIOS HLE en 0xC80). Si no hay ninguna, solo hace RFE. */
void psx_exception_return(void) {
    psx_rfe();
    if (exc_depth > 0) longjmp(exc_jmp[exc_depth - 1], 1);
}

/* ¿Hay en 0x80 un manejador propio del juego? En 0x80 la BIOS HLE deja el
 * mismo salto que la BIOS original (a su manejador en 0xC80); muchos juegos
 * lo copian antes de poner el suyo y le pasan las excepciones que no tratan. */
static int have_exception_handler(void) {
    uint32_t w0 = RD32(0x80000080u), w1 = RD32(0x80000084u), w2 = RD32(0x80000088u);
    if (bios_hle_enabled && w0 == HLE_EXC_STUB0 && w1 == HLE_EXC_STUB1 && w2 == HLE_EXC_STUB2) return 0;
    return (w0 | w1) != 0;
}

void psx_syscall(uint32_t pc) {
    if (bios_hle_enabled && !have_exception_handler()) {
        /* HLE de los syscalls del kernel de Sony. La BIOS cambia 0x404 dentro de
         * la excepción (IEp) y RFE lo pasa a IEc; aquí no hay excepción, así que
         * se cambia directamente IEc (bit 0) junto con IM2 (bit 10). */
        uint32_t sr = cpu.cop0[12];
        switch (R(4)) {
        case 1: R(2) = (sr & 0x401) == 0x401; cpu.cop0[12] = sr & ~0x401u; return;  /* EnterCriticalSection */
        case 2: cpu.cop0[12] = sr | 0x401u; cpu.next_event = cpu.cycles; return;     /* ExitCriticalSection */
        default: return;
        }
    }
    run_exception(8, pc + 4);
}

void psx_break(uint32_t pc) {
    psx_log("[runtime] instrucción BREAK en %08X\n", pc);
    if (have_exception_handler()) run_exception(9, pc + 4);
}

void psx_invalid(uint32_t pc, uint32_t word) {
    psx_log("[runtime] instrucción no válida %08X en %08X\n", word, pc);
    psx_exit(0x7F);
}

/* ------------------------------------------------------------ eventos/IRQ */
void psx_events(uint32_t next_pc) {
    hw_schedule();   /* VBlank, timers… actualiza hw_istat y cpu.next_event */
    uint32_t sr = cpu.cop0[12];
    uint32_t ip = (cpu.cop0[13] & 0x300u) | ((hw_istat & hw_imask) ? 0x400u : 0);   /* IP0/IP1 software, IP2 hardware */
    if (!(sr & 1) || !(ip & sr & 0x700u) || bios_hle_busy()) return;
    if (have_exception_handler()) {          /* manejador propio del juego (o BIOS real) */
        run_exception(0, next_pc);
    } else if (bios_hle_enabled && (ip & sr & 0x400u)) {   /* kernel HLE: cadenas, eventos y HookEntryInt */
        bios_hle_interrupt(next_pc);
    }
}

/* ------------------------------------------------------------------ log */
void psx_log(const char *fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    for (char *p = buf; *p; p++) plat_putchar(*p);
}

/* --------------------------------------------------------------- arranque */
void psx_exit(int code) {
    exit_code = code;
    longjmp(exit_jmp, 1);
}

int psx_run(void) {
    memset(&cpu, 0, sizeof(cpu));
    mem_init();
    hw_reset();
    gpu_reset();
    build_tables();
    /* copiar el ejecutable a la RAM emulada */
    for (uint32_t k = 0; k < psx_exe.text_size; k++) WR8(psx_exe.text_addr + k, psx_exe_body[k]);
    if (psx_exe.bss_size)
        for (uint32_t k = 0; k < psx_exe.bss_size; k++) WR8(psx_exe.bss_addr + k, 0);
    mem_protect_code();
    bios_hle_reset();
    R(28) = psx_exe.gp;
    R(29) = R(30) = psx_exe.sp;
    R(31) = 0xFFFFFFF0u;   /* retorno final = fin del programa */
    cpu.cop0[12] = 0x10900000u;  /* SR inicial típico tras la BIOS (COP2 habilitado) */
    cpu.cop0[15] = 0x00000002u;  /* PRID del R3000A */
    hw_schedule();
    psx_log("[runtime] %s: arranque en %08X (%d funciones recompiladas)\n", psx_game_id, psx_exe.pc, psx_func_count);
    if (setjmp(exit_jmp) == 0) {
        psx_call(psx_exe.pc);
        exit_code = (int)R(2);
    }
    psx_log("[runtime] fin del programa, código %d\n", exit_code);
    return exit_code;
}
