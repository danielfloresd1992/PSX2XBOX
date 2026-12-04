/* Mapa de memoria de PlayStation: RAM, scratchpad, BIOS e I/O.
 * Las páginas de 4 KB con código recompilado se marcan como protegidas: una
 * escritura sobre código (overlays, código automodificable) invalida las
 * funciones afectadas, que pasan a ejecutarse con el intérprete. */
#include "psxrt.h"
#include <stdlib.h>

uint8_t psx_ram[0x200000];
static uint8_t psx_scratch[0x1000];
static uint8_t psx_bios[0x80000];

uint8_t *mem_rpage[PSX_PAGE_COUNT];
static uint8_t *wpage_normal[PSX_PAGE_COUNT];
static uint8_t *wpage_isolated[PSX_PAGE_COUNT];   /* todo NULL: caché aislada */
uint8_t **mem_wpage = wpage_normal;

/* Páginas de RAM con código recompilado (2 MB / 4 KB = 512 páginas) */
static uint8_t code_page[512];

static void map(uint32_t phys, uint8_t *host, uint32_t size, int writable) {
    for (uint32_t off = 0; off < size; off += 0x1000) {
        mem_rpage[(phys + off) >> PSX_PAGE_SHIFT] = host + off;
        if (writable) wpage_normal[(phys + off) >> PSX_PAGE_SHIFT] = host + off;
    }
}

void mem_init(void) {
    memset(mem_rpage, 0, sizeof(mem_rpage));
    memset(wpage_normal, 0, sizeof(wpage_normal));
    memset(wpage_isolated, 0, sizeof(wpage_isolated));
    memset(code_page, 0, sizeof(code_page));
    memset(psx_ram, 0, sizeof(psx_ram));
    memset(psx_scratch, 0, sizeof(psx_scratch));
    /* 2 MB de RAM reflejados 4 veces en los primeros 8 MB */
    for (int m = 0; m < 4; m++) map(m * 0x200000, psx_ram, 0x200000, 1);
    /* Scratchpad de 1 KB (página de 4 KB con espejo) */
    map(0x1F800000, psx_scratch, 0x1000, 1);
    /* BIOS: solo lectura */
    map(0x1FC00000, psx_bios, 0x80000, 0);
    mem_wpage = wpage_normal;
}

void mem_protect_code(void) {
    for (int i = 0; i < psx_func_count; i++) {
        uint32_t s = psx_func_table[i].start & 0x1FFFFF, e = (psx_func_table[i].end - 1) & 0x1FFFFF;
        for (uint32_t p = s >> 12; p <= (e >> 12) && p < 512; p++) code_page[p] = 1;
    }
    for (int p = 0; p < 512; p++)
        if (code_page[p])
            for (int m = 0; m < 4; m++) wpage_normal[(m * 0x200000 + p * 0x1000) >> PSX_PAGE_SHIFT] = NULL;
}

void mem_set_cache_isolated(int iso) {
    mem_wpage = iso ? wpage_isolated : wpage_normal;
}

/* Escritura en página con código: si toca una función, se invalida */
static int code_write_check(uint32_t phys) {
    if (phys >= 0x800000 || !code_page[(phys & 0x1FFFFF) >> 12]) return 0;
    psx_invalidate_code(phys & 0x1FFFFF);
    return 1;
}

/* ------------------------------------------------------------ ruta lenta */
static int is_ram(uint32_t phys) { return phys < 0x800000; }

uint32_t mem_slow_r8(uint32_t a) {
    uint32_t phys = a & 0x1FFFFFFF;
    if (a >= 0xC0000000u) return 0;
    if (phys >= 0x1F801000 && phys < 0x1F803000) return hw_read(phys, 1) & 0xFF;
    if (phys >= 0x1F000000 && phys < 0x1F800000) return 0xFF;  /* expansión 1: vacío */
    return 0;
}
uint32_t mem_slow_r16(uint32_t a) {
    uint32_t phys = a & 0x1FFFFFFF;
    if (a >= 0xC0000000u) return 0;
    if (phys >= 0x1F801000 && phys < 0x1F803000) return hw_read(phys, 2) & 0xFFFF;
    if (phys >= 0x1F000000 && phys < 0x1F800000) return 0xFFFF;
    return 0;
}
uint32_t mem_slow_r32(uint32_t a) {
    uint32_t phys = a & 0x1FFFFFFF;
    if (a >= 0xC0000000u) return 0;   /* KSEG2: control de caché */
    if (phys >= 0x1F801000 && phys < 0x1F803000) return hw_read(phys, 4);
    if (phys >= 0x1F000000 && phys < 0x1F800000) return 0xFFFFFFFFu;
    return 0;
}

#define SLOW_WRITE(bits, store)                                                        \
    uint32_t phys = a & 0x1FFFFFFF;                                                    \
    if (a >= 0xC0000000u) return;                                                      \
    if (mem_wpage == wpage_isolated) return; /* caché aislada: la RAM no cambia */     \
    if (is_ram(phys)) {                                                                \
        code_write_check(phys);                                                        \
        store;                                                                         \
        return;                                                                        \
    }                                                                                  \
    if (phys >= 0x1F801000 && phys < 0x1F803000) { hw_write(phys, v, bits / 8); return; }

void mem_slow_w8(uint32_t a, uint32_t v)  { SLOW_WRITE(8,  psx_ram[phys & 0x1FFFFF] = (uint8_t)v) }
void mem_slow_w16(uint32_t a, uint32_t v) { SLOW_WRITE(16, { uint16_t x = (uint16_t)v; memcpy(&psx_ram[phys & 0x1FFFFE], &x, 2); }) }
void mem_slow_w32(uint32_t a, uint32_t v) { SLOW_WRITE(32, memcpy(&psx_ram[phys & 0x1FFFFC], &v, 4)) }

/* Carga opcional de una BIOS real (volcada por el usuario de su propia consola) */
int mem_load_bios(const uint8_t *data, uint32_t size) {
    if (size != 0x80000) return 0;
    memcpy(psx_bios, data, size);
    return 1;
}
