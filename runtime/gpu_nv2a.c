/* GPU de PlayStation dibujada por la GPU NV2A del Xbox (por hardware, vía pbkit de nxdk).
 *
 * gpu.c decodifica los comandos GP0/GP1 del juego y llama aquí con primitivas
 * ya armadas; aquí se convierten en comandos de la NV2A:
 *
 *  - La VRAM de PS1 (1024x512 a 16 bits) es una superficie X1R5G5B5 en memoria
 *    de video donde la NV2A dibuja directamente (render target).
 *  - Polígonos, sprites y líneas se envían como triángulos del pipeline fijo
 *    con color por vértice (gouraud) y coordenadas de textura.
 *  - Las texturas de PS1 (4/8 bits con paleta o 15 bits) se decodifican a
 *    A8R8G8B8 en una caché de texturas. La semitransparencia usa el blending
 *    de la NV2A y la modulación color x textura usa los register combiners.
 *  - Copias VRAM->VRAM y transferencias CPU<->VRAM las hace la CPU sobre una
 *    copia "sombra" de la VRAM en formato PS1, sincronizada por bloques.
 *  - En cada VBlank la zona visible se escala a 640x480 en el back buffer.
 *
 * Limitaciones conocidas: no se implementa la comprobación del bit de máscara
 * (GP0 E6 bit 1) en lo que dibuja la NV2A, y el bit 15 de los texels no pasa
 * a la VRAM (el bit de máscara escrito es el de E6). */
#ifdef XBOX
#include "gpu_backend.h"
#include <hal/debug.h>
#include <hal/video.h>
#include <hal/xbox.h>
#include <windows.h>
#include <xboxkrnl/xboxkrnl.h>
#include <pbkit/pbkit.h>
#include <stdlib.h>
#include <string.h>

/* Puntero del pushbuffer: uint32_t* o DWORD* según la versión de nxdk */
typedef __typeof__(pb_begin()) pbptr;

/* ------------------------------------------- métodos de la clase 3D (NV097) */
#define K_WAIT_FOR_IDLE   0x0110
#define K_DMA_COLOR       0x0194
#define K_SURF_CLIP_H     0x0200
#define K_SURF_CLIP_V     0x0204
#define K_SURF_FORMAT     0x0208
#define K_SURF_PITCH      0x020C
#define K_SURF_COLOR_OFS  0x0210
#define K_ALPHA_ICW       0x0260
#define K_FINAL_CW0       0x0288
#define K_FINAL_CW1       0x028C
#define K_FOG_ENABLE      0x02A4
#define K_WCLIP_TYPE      0x02B4
#define K_WCLIP_H         0x02C0   /* 8 ventanas */
#define K_WCLIP_V         0x02E0   /* 8 ventanas */
#define K_ALPHA_TEST      0x0300
#define K_BLEND           0x0304
#define K_CULL            0x0308
#define K_DEPTH_TEST      0x030C
#define K_DITHER          0x0310
#define K_LIGHTING        0x0314
#define K_POINT_PARAMS    0x0318
#define K_POINT_SMOOTH    0x031C
#define K_LINE_SMOOTH     0x0320
#define K_POLY_SMOOTH     0x0324
#define K_SKIN            0x0328
#define K_STENCIL_TEST    0x032C
#define K_ALPHA_FUNC      0x033C
#define K_ALPHA_REF       0x0340
#define K_BLEND_SF        0x0344
#define K_BLEND_DF        0x0348
#define K_BLEND_COLOR     0x034C
#define K_BLEND_EQ        0x0350
#define K_COLOR_MASK      0x0358
#define K_DEPTH_MASK      0x035C
#define K_SHADE_MODEL     0x037C
#define K_FRONT_POLY      0x038C
#define K_BACK_POLY       0x0390
#define K_CLIP_MIN        0x0394
#define K_CLIP_MAX        0x0398
#define K_NORMALIZE       0x03A4
#define K_SPECULAR        0x03B8
#define K_LIGHT_MASK      0x03BC
#define K_TEXGEN_S        0x03C0   /* S,T,R,Q; 0x10 por etapa */
#define K_TEXMATRIX_EN    0x0420   /* 4 por etapa */
#define K_MODELVIEW       0x0480
#define K_INV_MODELVIEW   0x0580
#define K_COMPOSITE       0x0680
#define K_VP_OFFSET       0x0A20
#define K_ALPHA_OCW       0x0AA0
#define K_COLOR_ICW       0x0AC0
#define K_VP_SCALE        0x0AF0
#define K_VERTEX4F        0x1518
#define K_DIFFUSE4I       0x156C
#define K_TEXCOORD0_2F    0x1590
#define K_VTX_FORMAT      0x1760   /* 16 atributos */
#define K_BEGIN_END       0x17FC
#define K_TEX_OFFSET      0x1B00   /* etapa 0; 0x40 por etapa */
#define K_TEX_CONTROL0    0x1B0C
#define K_TEX_RECT        0x1B1C
#define K_ZMINMAX         0x1D78
#define K_CLEAR_VALUE     0x1D90
#define K_CLEAR           0x1D94
#define K_CLEAR_H         0x1D98
#define K_CLEAR_V         0x1D9C
#define K_COLOR_OCW       0x1E40
#define K_COMBINER_CTL    0x1E60
#define K_SHADER_PROG     0x1E70
#define K_SHADER_INPUT    0x1E78
#define K_XF_MODE         0x1E94
#define K_XF_CXT_WRITE    0x1E98
#define K_XF_CONST_LOAD   0x1EA4

/* formato de superficie: color | zeta Z16 | tipo pitch */
#define SURF_Z1R5G5B5     0x111    /* bit 15 escrito a 0 */
#define SURF_O1R5G5B5     0x112    /* bit 15 escrito a 1 (bit de máscara de PS1) */
/* formato de textura: DMA_A | borde de color | 2D | formato lineal | 1 nivel */
#define TEX_A8R8G8B8_LIN  0x00011229
#define TEX_X1R5G5B5_LIN  0x00011C29
#define FILTER_NEAREST    0x01012000
#define FILTER_LINEAR     0x02022000

#define PIX_OFS  0.5f          /* la NV2A muestrea en el centro del píxel (x+0.5) y la PS1 en x */
#define UV_EPS   (1.0f / 32)   /* para que un UV entero no caiga en el texel anterior */

#define VW 1024
#define VH 512
/* bloques de 64x8 píxeles para saber qué zonas cambió cada lado */
#define BCOLS (VW >> 6)
#define BROWS (VH >> 3)

/* ------------------------------------------------------------- memoria */
static volatile uint16_t *surf;           /* VRAM que dibuja la NV2A (formato NV: R en bits 10-14) */
static uint32_t surf_phys;
static uint16_t shadow[VW * VH];          /* copia en formato PS1 (R en bits 0-4) */
static uint16_t copy_tmp[VW * VH];
static uint8_t blk_gpu[BROWS * BCOLS];    /* la NV2A dibujó aquí: la sombra está desactualizada */
static uint32_t blk_gen[BROWS * BCOLS];   /* momento de la última modificación */
static uint32_t gen_counter = 1;

static uint32_t *tex24;                   /* modo de 24 bits (vídeos): imagen convertida por la CPU */
static uint32_t tex24_phys;

/* --------------------------------------------------------- pushbuffer */
#define PB_BLOCK_MAX 1024            /* dwords por bloque antes de enviarlo a la GPU */
#define PB_RESET_AT  (256 * 1024)    /* volver al inicio del pushbuffer (2 MB) pasado 1 MB */

static pbptr pb_cur, pb_blk;
static uint32_t pb_used;             /* dwords desde el último pb_reset */
static int prims_open;               /* dentro de BEGIN_END(TRIANGLES) */
static int gpu_pending;              /* hay trabajo enviado desde la última espera */
static uint32_t idle_epoch = 1;      /* sube cada vez que la GPU queda ociosa */

#define HDR(m, n) (((uint32_t)(n) << 18) | (uint32_t)(m))

static inline uint32_t f2u(float f) { union { float f; uint32_t u; } c; c.f = f; return c.u; }

static void pb_flush(void) {
    if (!pb_cur) return;
    if (prims_open) { pb_cur[0] = HDR(K_BEGIN_END, 1); pb_cur[1] = 0; pb_cur += 2; prims_open = 0; }
    pb_used += (uint32_t)(pb_cur - pb_blk);
    pb_end(pb_cur);
    pb_cur = NULL;
    gpu_pending = 1;
}

/* Garantiza espacio para n dwords en el bloque abierto */
static void need(int n) {
    if (pb_cur && (pb_cur - pb_blk) + n > PB_BLOCK_MAX) pb_flush();
    if (!pb_cur) {
        if (pb_used + PB_BLOCK_MAX + (uint32_t)n > PB_RESET_AT) { pb_reset(); pb_used = 0; }
        pb_cur = pb_blk = pb_begin();
    }
}

static inline void push1(uint32_t m, uint32_t a) { pb_cur[0] = HDR(m, 1); pb_cur[1] = a; pb_cur += 2; }

static void pushv(uint32_t m, const uint32_t *v, int n) {
    *pb_cur++ = HDR(m, n);
    for (int i = 0; i < n; i++) *pb_cur++ = v[i];
}

static void pushf(uint32_t m, const float *v, int n) {
    *pb_cur++ = HDR(m, n);
    for (int i = 0; i < n; i++) *pb_cur++ = f2u(v[i]);
}

/* Espacio para métodos de estado (no permitidos entre BEGIN y END) */
static void st(int n) {
    if (prims_open) { need(2); if (prims_open) { push1(K_BEGIN_END, 0); prims_open = 0; } }
    need(n);
}

/* Espera a que la NV2A termine todo lo enviado */
static void wait_idle(void) {
    pb_flush();
    if (gpu_pending) {
        while (pb_busy()) { }
        gpu_pending = 0;
        idle_epoch++;
    }
}

/* -------------------------------------------------- caché de estado */
static struct {
    int target;              /* 0 desconocido, 1 VRAM (Z1), 2 VRAM (O1), 3 back buffer */
    int cx1, cy1, cx2, cy2;  /* recorte (ventana 0, inclusivo); cx1 = -1: desconocido */
    int tex;                 /* -2 desconocido, -1 sin textura, >= 0 identificador */
    uint32_t tex_filter;
    int tex_kill;
    int comb, blend, atest, dither;
} hw;

static void hw_invalidate(void) {
    hw.target = 0; hw.cx1 = -1; hw.tex = -2;
    hw.comb = -1; hw.blend = -2; hw.atest = -1; hw.dither = -1;
}

static void set_target_vram(int mask) {
    int t = mask ? 2 : 1;
    if (hw.target == t) return;
    st(20);
    if (hw.target != 1 && hw.target != 2) {
        push1(K_DMA_COLOR, 3);                         /* DMA_A: toda la RAM desde 0 */
        push1(K_SURF_PITCH, (VW * 2) | ((VW * 2) << 16));
        push1(K_SURF_COLOR_OFS, surf_phys);
        push1(K_DEPTH_TEST, 0);
        push1(K_STENCIL_TEST, 0);
    }
    push1(K_SURF_FORMAT, mask ? SURF_O1R5G5B5 : SURF_Z1R5G5B5);
    push1(K_SURF_CLIP_H, VW << 16);
    push1(K_SURF_CLIP_V, VH << 16);
    hw.target = t;
}

static void set_clip(int x1, int y1, int x2, int y2) {
    if (hw.cx1 == x1 && hw.cy1 == y1 && hw.cx2 == x2 && hw.cy2 == y2) return;
    uint32_t h[8], v[8];
    for (int i = 0; i < 8; i++) { h[i] = ((uint32_t)x2 << 16) | (uint32_t)x1; v[i] = ((uint32_t)y2 << 16) | (uint32_t)y1; }
    st(18);
    pushv(K_WCLIP_H, h, 8);
    pushv(K_WCLIP_V, v, 8);
    hw.cx1 = x1; hw.cy1 = y1; hw.cx2 = x2; hw.cy2 = y2;
}

static void set_tex(int id, uint32_t phys, uint32_t fmt, int w, int h, int pitch, uint32_t filter, int kill) {
    if (hw.tex == id && hw.tex_filter == filter && hw.tex_kill == kill) return;
    uint32_t t[6] = {
        phys, fmt,
        0x00030303,                                         /* U, V, P: clamp to edge */
        0x40000000u | 0x3FFC0u | (kill ? 4u : 0u),          /* habilitada; alpha kill */
        (uint32_t)pitch << 16,
        filter,
    };
    st(12);
    pushv(K_TEX_OFFSET, t, 6);
    push1(K_TEX_RECT, ((uint32_t)w << 16) | (uint32_t)h);
    push1(K_SHADER_PROG, 1);                                /* etapa 0: textura 2D */
    hw.tex = id; hw.tex_filter = filter; hw.tex_kill = kill;
}

static void set_notex(void) {
    if (hw.tex == -1) return;
    st(4);
    push1(K_TEX_CONTROL0, 0);
    push1(K_SHADER_PROG, 0);
    hw.tex = -1;
}

/* 0 = color del vértice, 1 = textura tal cual, 2 = textura x color x 2 (128 = 1.0) */
static void set_comb(int c) {
    static const uint32_t cicw[3] = { 0x04200000, 0x08200000, 0x08040000 };
    static const uint32_t cocw[3] = { 0x00000C00, 0x00000C00, 0x00010C00 };
    static const uint32_t aicw[3] = { 0x14200000, 0x18200000, 0x18200000 };
    if (hw.comb == c) return;
    st(8);
    push1(K_COLOR_ICW, cicw[c]);
    push1(K_COLOR_OCW, cocw[c]);
    push1(K_ALPHA_ICW, aicw[c]);
    push1(K_ALPHA_OCW, 0x00000C00);
    hw.comb = c;
}

/* Semitransparencia de PS1: 0 = B/2+F/2, 1 = B+F, 2 = B-F, 3 = B+F/4 (-1 = sin mezcla) */
static void set_blend(int abr) {
    static const uint32_t sf[4] = { 0x8001, 0x0001, 0x0001, 0x8001 };   /* CONSTANT_COLOR / ONE */
    static const uint32_t df[4] = { 0x8001, 0x0001, 0x0001, 0x0001 };
    static const uint32_t eq[4] = { 0x8006, 0x8006, 0x800B, 0x8006 };   /* ADD / REVERSE_SUBTRACT */
    static const uint32_t bc[4] = { 0x80808080, 0, 0, 0x40404040 };
    if (hw.blend == abr) return;
    st(10);
    if (abr < 0) push1(K_BLEND, 0);
    else {
        push1(K_BLEND, 1);
        push1(K_BLEND_SF, sf[abr]);
        push1(K_BLEND_DF, df[abr]);
        push1(K_BLEND_EQ, eq[abr]);
        push1(K_BLEND_COLOR, bc[abr]);
    }
    hw.blend = abr;
}

/* Prueba de alfa: 0 apagada, 1 alfa > 0x40, 2 alfa > 0xC0, 3 alfa < 0xC0 */
static void set_atest(int a) {
    if (hw.atest == a) return;
    st(6);
    if (!a) push1(K_ALPHA_TEST, 0);
    else {
        push1(K_ALPHA_TEST, 1);
        push1(K_ALPHA_FUNC, a == 3 ? 0x201 : 0x204);   /* LESS / GREATER */
        push1(K_ALPHA_REF, a == 1 ? 0x40 : 0xC0);
    }
    hw.atest = a;
}

static void set_dither(int d) {
    if (hw.dither == d) return;
    st(2);
    push1(K_DITHER, (uint32_t)d);
    hw.dither = d;
}

/* -------------------------------------------- VRAM: sombra y superficie */
/* Intercambia los campos R y B de 5 bits de dos píxeles (PS1 <-> NV) */
static inline uint32_t swap2(uint32_t t) {
    return (t & 0x83E083E0u) | ((t & 0x001F001Fu) << 10) | ((t >> 10) & 0x001F001Fu);
}
static inline uint16_t swap1(uint16_t t) { return (uint16_t)swap2(t); }

/* Bloques (índices) que cubren [start, start+len) con vuelta en el borde */
static int block_span(int start, int len, int shift, int count, int *out) {
    int total = count << shift, n = 0;
    if (len <= 0) return 0;
    start &= total - 1;
    if (len >= total) { for (n = 0; n < count; n++) out[n] = n; return count; }
    for (int b = start >> shift; b <= (start + len - 1) >> shift; b++) out[n++] = b & (count - 1);
    return n;
}

/* Marca un rectángulo como modificado (por la NV2A o por la CPU) */
static void mark(int x, int y, int w, int h, int by_gpu) {
    int cols[BCOLS + 1], rows[BROWS + 1];
    int nc = block_span(x, w, 6, BCOLS, cols), nr = block_span(y, h, 3, BROWS, rows);
    uint32_t g = ++gen_counter;
    for (int r = 0; r < nr; r++)
        for (int c = 0; c < nc; c++) {
            int i = rows[r] * BCOLS + cols[c];
            blk_gen[i] = g;
            if (by_gpu) blk_gpu[i] = 1;
        }
}

/* ¿Cambió algún bloque del rectángulo después de 'stamp'? */
static int region_newer(int x, int y, int w, int h, uint32_t stamp) {
    int cols[BCOLS + 1], rows[BROWS + 1];
    int nc = block_span(x, w, 6, BCOLS, cols), nr = block_span(y, h, 3, BROWS, rows);
    for (int r = 0; r < nr; r++) {
        const uint32_t *g = &blk_gen[rows[r] * BCOLS];
        for (int c = 0; c < nc; c++) if (g[cols[c]] > stamp) return 1;
    }
    return 0;
}

/* Trae a la sombra lo que dibujó la NV2A en el rectángulo */
static void sync_rect(int x, int y, int w, int h) {
    int cols[BCOLS + 1], rows[BROWS + 1];
    int nc = block_span(x, w, 6, BCOLS, cols), nr = block_span(y, h, 3, BROWS, rows);
    for (int r = 0; r < nr; r++)
        for (int c = 0; c < nc; c++) {
            int i = rows[r] * BCOLS + cols[c];
            if (!blk_gpu[i]) continue;
            wait_idle();
            for (int j = 0; j < 8; j++) {
                int off = ((rows[r] << 3) + j) * VW + (cols[c] << 6);
                const volatile uint32_t *s = (const volatile uint32_t *)&surf[off];
                uint32_t *d = (uint32_t *)&shadow[off];
                for (int k = 0; k < 32; k++) d[k] = swap2(s[k]);
            }
            blk_gpu[i] = 0;
        }
}

/* Escritura de la CPU en la VRAM (requiere la GPU ociosa) */
static void cpu_store(int x, int y, int w, int h, const uint16_t *src) {
    uint16_t mset = gpu_env.mask_set ? 0x8000 : 0;
    int chk = gpu_env.mask_check;
    for (int j = 0; j < h; j++) {
        int yy = (y + j) & (VH - 1);
        uint16_t *srow = &shadow[yy * VW];
        volatile uint16_t *vrow = &surf[yy * VW];
        const uint16_t *s = src + j * w;
        for (int i = 0; i < w; i++) {
            int xx = (x + i) & (VW - 1);
            if (chk && (srow[xx] & 0x8000)) continue;
            uint16_t v = s[i] | mset;
            srow[xx] = v;
            vrow[xx] = swap1(v);
        }
    }
    mark(x, y, w, h, 0);
}

/* ------------------------------------------------- caché de texturas */
#define NSLOT_MAX  64
#define SLOT_BYTES (256 * 256 * 4)

typedef struct {
    uint64_t key;
    int valid;
    uint32_t stamp;        /* gen_counter cuando se decodificó */
    uint32_t used_epoch;   /* idle_epoch de su último uso por la GPU */
    uint32_t lru;
    int has_solid, has_stp;
    uint32_t *mem;
    uint32_t phys;
} tslot;

static tslot slots[NSLOT_MAX];
static int nslots;
static uint32_t lru_clock;
static int last_slot = -1;

static uint64_t tex_key(const gpu_prim *p, int tpf) {
    uint64_t k = (uint64_t)(p->tpx >> 6) | ((uint64_t)(p->tpy >> 8) << 4) | ((uint64_t)tpf << 5);
    if (tpf < 2) k |= ((uint64_t)(p->clx >> 4) << 7) | ((uint64_t)(p->cly & 511) << 13);
    k |= ((uint64_t)gpu_env.tw_mx << 22) | ((uint64_t)gpu_env.tw_my << 27)
       | ((uint64_t)gpu_env.tw_ox << 32) | ((uint64_t)gpu_env.tw_oy << 37);
    return k | (1ull << 63);
}

static inline uint32_t texel_argb(uint16_t t) {
    if (t == 0) return 0;                                   /* transparente */
    uint32_t r = t & 31, g = (t >> 5) & 31, b = (t >> 10) & 31;
    r = (r << 3) | (r >> 2); g = (g << 3) | (g >> 2); b = (b << 3) | (b >> 2);
    return ((t & 0x8000) ? 0x80000000u : 0xFF000000u) | (r << 16) | (g << 8) | b;
}

/* Decodifica la página de textura completa (256x256 texels) a A8R8G8B8 */
static void tex_decode(tslot *s, const gpu_prim *p, int tpf) {
    int pw = tpf == 0 ? 64 : tpf == 1 ? 128 : 256;
    sync_rect(p->tpx, p->tpy, pw, 256);
    uint32_t clut[256];
    if (tpf < 2) {
        int n = tpf ? 256 : 16;
        sync_rect(p->clx, p->cly, n, 1);
        const uint16_t *crow = &shadow[(p->cly & (VH - 1)) * VW];
        for (int i = 0; i < n; i++) clut[i] = texel_argb(crow[(p->clx + i) & (VW - 1)]);
    }
    int umask = ~(gpu_env.tw_mx * 8) & 0xFF, uor = (gpu_env.tw_ox & gpu_env.tw_mx) * 8;
    int vmask = ~(gpu_env.tw_my * 8) & 0xFF, vor = (gpu_env.tw_oy & gpu_env.tw_my) * 8;
    int ux[256];
    for (int u = 0; u < 256; u++) ux[u] = ((u & umask) | uor) & 0xFF;
    uint32_t seen = 0;
    for (int v = 0; v < 256; v++) {
        int vv = ((v & vmask) | vor) & 0xFF;
        const uint16_t *row = &shadow[((p->tpy + vv) & (VH - 1)) * VW];
        uint32_t *dst = s->mem + v * 256;
        for (int u = 0; u < 256; u++) {
            int uu = ux[u];
            uint32_t c;
            if (tpf == 0) {
                uint16_t w = row[(p->tpx + (uu >> 2)) & (VW - 1)];
                c = clut[(w >> ((uu & 3) * 4)) & 0xF];
            } else if (tpf == 1) {
                uint16_t w = row[(p->tpx + (uu >> 1)) & (VW - 1)];
                c = clut[(w >> ((uu & 1) * 8)) & 0xFF];
            } else {
                c = texel_argb(row[(p->tpx + uu) & (VW - 1)]);
            }
            seen |= 1u << (c >> 30);    /* 0x00 -> bit 0, 0x80 -> bit 2, 0xFF -> bit 3 */
            dst[u] = c;
        }
    }
    s->has_stp = (seen >> 2) & 1;
    s->has_solid = (seen >> 3) & 1;
    s->stamp = gen_counter;
}

/* Devuelve la ranura con la página de textura de la primitiva, válida para
 * la zona de UV [u1,u2]x[v1,v2] que usa */
static tslot *tex_get(const gpu_prim *p, int u1, int v1, int u2, int v2) {
    int tpf = p->tpf > 2 ? 2 : p->tpf;
    uint64_t key = tex_key(p, tpf);
    if (gpu_env.tw_mx | gpu_env.tw_my) { u1 = v1 = 0; u2 = v2 = 255; }
    int sh = tpf == 0 ? 2 : tpf == 1 ? 1 : 0;
    int rx = p->tpx + (u1 >> sh), rw = (u2 >> sh) - (u1 >> sh) + 1;
    int ry = p->tpy + v1, rh = v2 - v1 + 1;

    tslot *s = NULL;
    if (last_slot >= 0 && slots[last_slot].valid && slots[last_slot].key == key) s = &slots[last_slot];
    else for (int i = 0; i < nslots; i++) if (slots[i].valid && slots[i].key == key) { s = &slots[i]; break; }

    if (s) {
        int stale = region_newer(rx, ry, rw, rh, s->stamp);
        if (!stale && tpf < 2) stale = region_newer(p->clx, p->cly, tpf ? 256 : 16, 1, s->stamp);
        if (!stale) goto done;
        s->valid = 0;     /* la VRAM cambió: decodificar de nuevo */
    }
    /* ranura libre o la menos usada */
    s = NULL;
    for (int i = 0; i < nslots; i++) if (!slots[i].valid) { s = &slots[i]; break; }
    if (!s) {
        s = &slots[0];
        for (int i = 1; i < nslots; i++) if (slots[i].lru < s->lru) s = &slots[i];
    }
    if (s->used_epoch == idle_epoch) wait_idle();   /* la GPU aún podría estar leyéndola */
    tex_decode(s, p, tpf);
    s->key = key;
    s->valid = 1;
    if (hw.tex == (int)(s - slots)) hw.tex = -2;     /* mismo sitio, contenido nuevo: volver a enlazar */
done:
    s->lru = ++lru_clock;
    s->used_epoch = idle_epoch;
    last_slot = (int)(s - slots);
    return s;
}

/* ------------------------------------------------------------ dibujo */
typedef struct { float x, y, s, t; uint32_t c; } hvtx;

static inline uint32_t argb(int r, int g, int b) {
    return 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

static void emit(const hvtx *v, int n, int tex) {
    int per = tex ? 10 : 7;
    for (int i = 0; i < n; i += 3) {
        need(3 * per + 2);
        if (!prims_open) { push1(K_BEGIN_END, 5); prims_open = 1; }     /* TRIANGLES */
        for (int k = 0; k < 3; k++) {
            const hvtx *q = &v[i + k];
            pbptr p = pb_cur;
            p[0] = HDR(K_DIFFUSE4I, 1); p[1] = q->c;
            p += 2;
            if (tex) { p[0] = HDR(K_TEXCOORD0_2F, 2); p[1] = f2u(q->s); p[2] = f2u(q->t); p += 3; }
            p[0] = HDR(K_VERTEX4F, 4); p[1] = f2u(q->x); p[2] = f2u(q->y); p[3] = f2u(1.0f); p[4] = f2u(1.0f);
            pb_cur = p + 5;
        }
    }
}

/* Dibuja n vértices (triángulos) con el estado de la primitiva.
 * (bx1,by1)-(bx2,by2): caja que ocupa, para marcar la VRAM modificada. */
static void draw(const hvtx *v, int n, const gpu_prim *p, int dith,
                 int bx1, int by1, int bx2, int by2, int u1, int v1, int u2, int v2) {
    if (bx1 < gpu_env.clip_x1) bx1 = gpu_env.clip_x1;
    if (by1 < gpu_env.clip_y1) by1 = gpu_env.clip_y1;
    if (bx2 > gpu_env.clip_x2) bx2 = gpu_env.clip_x2;
    if (by2 > gpu_env.clip_y2) by2 = gpu_env.clip_y2;
    if (bx1 > bx2 || by1 > by2) return;

    tslot *ts = NULL;
    if (p->textured) ts = tex_get(p, u1, v1, u2, v2);   /* puede esperar a la GPU: antes de fijar estado */

    set_target_vram(gpu_env.mask_set);
    set_clip(gpu_env.clip_x1, gpu_env.clip_y1, gpu_env.clip_x2, gpu_env.clip_y2);
    if (ts) {
        set_tex((int)(ts - slots), ts->phys, TEX_A8R8G8B8_LIN, 256, 256, 1024, FILTER_NEAREST, 1);
        set_comb(p->raw ? 1 : 2);
    } else {
        set_notex();
        set_comb(0);
    }
    set_dither(dith);

    if (!p->semi) {
        set_blend(-1); set_atest(ts ? 1 : 0); emit(v, n, ts != NULL);
    } else if (!ts) {
        set_blend(p->abr); set_atest(0); emit(v, n, 0);
    } else {
        /* solo los texels con bit 15 se mezclan: dos pasadas separadas por el alfa */
        if (ts->has_solid) { set_blend(-1); set_atest(2); emit(v, n, 1); }
        if (ts->has_stp) { set_blend(p->abr); set_atest(3); emit(v, n, 1); }
    }
    mark(bx1, by1, bx2 - bx1 + 1, by2 - by1 + 1, 1);
}

static inline int min3(int a, int b, int c) { int m = a < b ? a : b; return m < c ? m : c; }
static inline int max3(int a, int b, int c) { int m = a > b ? a : b; return m > c ? m : c; }

void gpub_triangle(const gpu_vtx *a, const gpu_vtx *b, const gpu_vtx *c, const gpu_prim *p) {
    const gpu_vtx *src[3] = { a, b, c };
    hvtx v[3];
    for (int i = 0; i < 3; i++) {
        v[i].x = (float)src[i]->x + PIX_OFS;
        v[i].y = (float)src[i]->y + PIX_OFS;
        v[i].s = (float)src[i]->u + UV_EPS;
        v[i].t = (float)src[i]->v + UV_EPS;
        v[i].c = argb(src[i]->r, src[i]->g, src[i]->b);
    }
    int dith = gpu_env.dither && (p->gouraud || (p->textured && !p->raw));
    draw(v, 3, p, dith,
         min3(a->x, b->x, c->x), min3(a->y, b->y, c->y), max3(a->x, b->x, c->x), max3(a->y, b->y, c->y),
         min3(a->u, b->u, c->u), min3(a->v, b->v, c->v), max3(a->u, b->u, c->u), max3(a->v, b->v, c->v));
}

void gpub_rect(int x, int y, int w, int h, int u0, int v0, uint32_t rgb, const gpu_prim *p, int flip_x, int flip_y) {
    float x0 = (float)x + PIX_OFS, x1 = (float)(x + w) + PIX_OFS;
    float y0 = (float)y + PIX_OFS, y1 = (float)(y + h) + PIX_OFS;
    float s0 = (float)u0 + UV_EPS, s1 = (float)(flip_x ? u0 - w : u0 + w) + UV_EPS;
    float t0 = (float)v0 + UV_EPS, t1 = (float)(flip_y ? v0 - h : v0 + h) + UV_EPS;
    uint32_t col = argb(rgb & 0xFF, (rgb >> 8) & 0xFF, (rgb >> 16) & 0xFF);
    hvtx q[6] = {
        { x0, y0, s0, t0, col }, { x1, y0, s1, t0, col }, { x1, y1, s1, t1, col },
        { x0, y0, s0, t0, col }, { x1, y1, s1, t1, col }, { x0, y1, s0, t1, col },
    };
    /* zona de UV que usa (si se sale de 0-255, la PS1 da la vuelta: toda la página) */
    int ua = flip_x ? u0 - w + 1 : u0, ub = flip_x ? u0 : u0 + w - 1;
    int va = flip_y ? v0 - h + 1 : v0, vb = flip_y ? v0 : v0 + h - 1;
    if (ua < 0 || ub > 255) { ua = 0; ub = 255; }
    if (va < 0 || vb > 255) { va = 0; vb = 255; }
    draw(q, 6, p, 0, x, y, x + w - 1, y + h - 1, ua, va, ub, vb);
}

void gpub_line(const gpu_vtx *a, const gpu_vtx *b, int semi, int abr, int gouraud) {
    int x0 = a->x, y0 = a->y, x1 = b->x, y1 = b->y;
    uint32_t c0 = argb(a->r, a->g, a->b), c1 = argb(b->r, b->g, b->b);
    int dx = x1 - x0, dy = y1 - y0;
    hvtx q[4];
    /* paralelogramo de 1 píxel de grosor cuyo eje pasa por los centros de
     * los píxeles extremos: cubre un píxel por columna (o fila) */
    if (dx == 0 && dy == 0) {
        q[0] = (hvtx){ (float)x0, (float)y0, 0, 0, c0 };
        q[1] = (hvtx){ (float)x0 + 1, (float)y0, 0, 0, c0 };
        q[2] = (hvtx){ (float)x0 + 1, (float)y0 + 1, 0, 0, c0 };
        q[3] = (hvtx){ (float)x0, (float)y0 + 1, 0, 0, c0 };
    } else if (abs(dx) >= abs(dy)) {
        if (dx < 0) { int t; uint32_t tc; t = x0; x0 = x1; x1 = t; t = y0; y0 = y1; y1 = t; tc = c0; c0 = c1; c1 = tc; dx = -dx; dy = -dy; }
        float k = (float)dy / (float)dx;
        float ya = (float)y0 + 0.5f - 0.5f * k, yb = (float)y1 + 0.5f + 0.5f * k;
        q[0] = (hvtx){ (float)x0, ya - 0.5f, 0, 0, c0 };
        q[1] = (hvtx){ (float)x1 + 1, yb - 0.5f, 0, 0, c1 };
        q[2] = (hvtx){ (float)x1 + 1, yb + 0.5f, 0, 0, c1 };
        q[3] = (hvtx){ (float)x0, ya + 0.5f, 0, 0, c0 };
    } else {
        if (dy < 0) { int t; uint32_t tc; t = x0; x0 = x1; x1 = t; t = y0; y0 = y1; y1 = t; tc = c0; c0 = c1; c1 = tc; dx = -dx; dy = -dy; }
        float k = (float)dx / (float)dy;
        float xa = (float)x0 + 0.5f - 0.5f * k, xb = (float)x1 + 0.5f + 0.5f * k;
        q[0] = (hvtx){ xa - 0.5f, (float)y0, 0, 0, c0 };
        q[1] = (hvtx){ xa + 0.5f, (float)y0, 0, 0, c0 };
        q[2] = (hvtx){ xb + 0.5f, (float)y1 + 1, 0, 0, c1 };
        q[3] = (hvtx){ xb - 0.5f, (float)y1 + 1, 0, 0, c1 };
    }
    hvtx t[6] = { q[0], q[1], q[2], q[0], q[2], q[3] };
    gpu_prim p;
    memset(&p, 0, sizeof(p));
    p.semi = semi; p.abr = abr; p.gouraud = gouraud;
    draw(t, 6, &p, gpu_env.dither && gouraud,
         x0 < x1 ? x0 : x1, y0 < y1 ? y0 : y1, x0 > x1 ? x0 : x1, y0 > y1 ? y0 : y1, 0, 0, 0, 0);
}

/* ---------------------------------------------------- transferencias */
void gpub_fill(int x, int y, int w, int h, uint32_t rgb) {
    uint32_t r5 = (rgb & 0xFF) >> 3, g5 = ((rgb >> 8) & 0xFF) >> 3, b5 = ((rgb >> 16) & 0xFF) >> 3;
    uint32_t nv = (r5 << 10) | (g5 << 5) | b5;        /* píxel en formato NV, bit 15 = 0 */
    int xs[2][2], ys[2][2], nx = 0, ny = 0;
    if (w > VW) w = VW;
    if (h > VH) h = VH;
    if (x + w > VW) { xs[nx][0] = x; xs[nx++][1] = VW - x; xs[nx][0] = 0; xs[nx++][1] = x + w - VW; }
    else { xs[nx][0] = x; xs[nx++][1] = w; }
    if (y + h > VH) { ys[ny][0] = y; ys[ny++][1] = VH - y; ys[ny][0] = 0; ys[ny++][1] = y + h - VH; }
    else { ys[ny][0] = y; ys[ny++][1] = h; }

    set_target_vram(0);                 /* el relleno ignora la máscara */
    set_clip(0, 0, VW - 1, VH - 1);     /* y el área de dibujo */
    for (int j = 0; j < ny; j++)
        for (int i = 0; i < nx; i++) {
            int px = xs[i][0], pw = xs[i][1], py = ys[j][0], ph = ys[j][1];
            st(8);
            push1(K_CLEAR_H, ((uint32_t)(px + pw - 1) << 16) | (uint32_t)px);
            push1(K_CLEAR_V, ((uint32_t)(py + ph - 1) << 16) | (uint32_t)py);
            push1(K_CLEAR_VALUE, nv);
            push1(K_CLEAR, 0xF0);       /* R, G, B y A */
            mark(px, py, pw, ph, 1);
        }
}

void gpub_copy(int sx, int sy, int dx, int dy, int w, int h) {
    sync_rect(sx, sy, w, h);
    if (gpu_env.mask_check) sync_rect(dx, dy, w, h);
    wait_idle();
    for (int j = 0; j < h; j++) {
        const uint16_t *row = &shadow[((sy + j) & (VH - 1)) * VW];
        for (int i = 0; i < w; i++) copy_tmp[j * w + i] = row[(sx + i) & (VW - 1)];
    }
    cpu_store(dx, dy, w, h, copy_tmp);
}

void gpub_write(int x, int y, int w, int h, const uint16_t *src) {
    if (gpu_env.mask_check) sync_rect(x, y, w, h);
    wait_idle();
    cpu_store(x, y, w, h, src);
}

void gpub_read(int x, int y, int w, int h, uint16_t *dst) {
    sync_rect(x, y, w, h);
    for (int j = 0; j < h; j++) {
        const uint16_t *row = &shadow[((y + j) & (VH - 1)) * VW];
        for (int i = 0; i < w; i++) dst[j * w + i] = row[(x + i) & (VW - 1)];
    }
}

/* ------------------------------------------------------- presentación */
#define TEX_ID_VRAM  1000
#define TEX_ID_24    1001

void gpub_present(const gpu_display_t *d) {
    int W = (int)pb_back_buffer_width(), H = (int)pb_back_buffer_height();
    int ok = d->enabled && d->w > 0 && d->h > 0;

    wait_idle();                        /* lo dibujado en la VRAM ya está en memoria */
    if (ok && d->rgb24) {
        /* 24 bits (vídeos MDEC): la CPU convierte la zona visible */
        if (!tex24) {
            tex24 = MmAllocateContiguousMemoryEx(640 * 512 * 4, 0, 0x03FFAFFF, 0x1000, PAGE_READWRITE | PAGE_WRITECOMBINE);
            if (tex24) tex24_phys = (uint32_t)tex24 & 0x03FFFFFF;
        }
        if (!tex24) ok = 0;
        else {
            int w = d->w > 640 ? 640 : d->w, h = d->h > 512 ? 512 : d->h;
            sync_rect(d->x, d->y, (w * 3 + 1) / 2 + 1, h);
            for (int j = 0; j < h; j++) {
                const uint8_t *row = (const uint8_t *)&shadow[((d->y + j) & (VH - 1)) * VW];
                uint32_t *dst = tex24 + j * 640;
                int bx = d->x * 2;
                for (int i = 0; i < w; i++, bx += 3)
                    dst[i] = 0xFF000000u | ((uint32_t)row[bx & 2047] << 16) | ((uint32_t)row[(bx + 1) & 2047] << 8) | row[(bx + 2) & 2047];
            }
        }
    }

    pb_target_back_buffer();            /* pbkit: dibujar en el back buffer actual */
    hw.target = 3;
    hw.cx1 = -1;
    set_clip(0, 0, W - 1, H - 1);
    set_blend(-1);
    set_atest(0);
    set_dither(0);
    if (ok) {
        float s0, t0, s1, t1;
        if (d->rgb24) {
            int w = d->w > 640 ? 640 : d->w, h = d->h > 512 ? 512 : d->h;
            set_tex(TEX_ID_24, tex24_phys, TEX_A8R8G8B8_LIN, w, h, 640 * 4, FILTER_LINEAR, 0);
            s0 = 0; t0 = 0; s1 = (float)w; t1 = (float)h;
        } else {
            set_tex(TEX_ID_VRAM, surf_phys, TEX_X1R5G5B5_LIN, VW, VH, VW * 2, FILTER_LINEAR, 0);
            s0 = (float)d->x; t0 = (float)d->y; s1 = (float)(d->x + d->w); t1 = (float)(d->y + d->h);
        }
        set_comb(1);
        hvtx q[6] = {
            { 0, 0, s0, t0, 0xFFFFFFFF }, { (float)W, 0, s1, t0, 0xFFFFFFFF }, { (float)W, (float)H, s1, t1, 0xFFFFFFFF },
            { 0, 0, s0, t0, 0xFFFFFFFF }, { (float)W, (float)H, s1, t1, 0xFFFFFFFF }, { 0, (float)H, s0, t1, 0xFFFFFFFF },
        };
        emit(q, 6, 1);
    } else {
        st(8);                          /* pantalla apagada: negro */
        push1(K_CLEAR_H, ((uint32_t)(W - 1) << 16));
        push1(K_CLEAR_V, ((uint32_t)(H - 1) << 16));
        push1(K_CLEAR_VALUE, 0xFF000000);
        push1(K_CLEAR, 0xF0);
    }
    pb_flush();
    while (pb_busy()) { }
    while (pb_finished()) { }           /* intercambio de buffers en el próximo VBlank */
    pb_reset();
    pb_used = 0;
    gpu_pending = 1;
    idle_epoch++;
    hw_invalidate();                    /* pb_finished cambió el destino de dibujo */
}

/* ------------------------------------------------------- inicio */
static void fatal(const char *msg) {
    pb_show_debug_screen();
    debugPrint("\nERROR de la GPU NV2A: %s\nVolviendo al dashboard en 10 s...\n", msg);
    Sleep(10000);
    XLaunchXBE(NULL);
    for (;;) Sleep(1000);
}

static void init_state(void) {
    static const float ident[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
    static const float zero4[4] = { 0, 0, 0, 0 };
    static const uint32_t zero4u[4] = { 0, 0, 0, 0 };
    uint32_t vfmt[16];
    for (int i = 0; i < 16; i++) vfmt[i] = 2;       /* sin arrays de vértices: modo inmediato */

    /* pipeline fijo con matrices identidad: los vértices llegan en píxeles */
    st(56);
    push1(K_XF_MODE, 4);                /* FIXED, rango privilegiado */
    push1(K_XF_CXT_WRITE, 0);
    push1(K_XF_CONST_LOAD, 0);
    pushf(K_MODELVIEW, ident, 16);
    pushf(K_INV_MODELVIEW, ident, 12);
    pushf(K_COMPOSITE, ident, 16);
    st(12);
    pushf(K_VP_OFFSET, zero4, 4);
    pushf(K_VP_SCALE, zero4, 4);

    st(64);
    push1(K_LIGHTING, 0);
    push1(K_SPECULAR, 0);
    push1(K_FOG_ENABLE, 0);
    push1(K_NORMALIZE, 0);
    push1(K_SKIN, 0);
    push1(K_LIGHT_MASK, 0);
    push1(K_POINT_PARAMS, 0);
    push1(K_POINT_SMOOTH, 0);
    push1(K_LINE_SMOOTH, 0);
    push1(K_POLY_SMOOTH, 0);
    push1(K_CULL, 0);
    push1(K_DEPTH_TEST, 0);
    push1(K_STENCIL_TEST, 0);
    push1(K_DEPTH_MASK, 0);
    push1(K_COLOR_MASK, 0x01010101);
    push1(K_SHADE_MODEL, 0x1D01);       /* SMOOTH */
    push1(K_FRONT_POLY, 0x1B02);        /* FILL */
    push1(K_BACK_POLY, 0x1B02);
    push1(K_ZMINMAX, 1);                /* CULL_NEAR_FAR */
    push1(K_CLIP_MIN, f2u(0.0f));
    push1(K_CLIP_MAX, f2u(65535.0f));
    push1(K_WCLIP_TYPE, 0);             /* dibujar dentro de la ventana */
    push1(K_COMBINER_CTL, 1);           /* una etapa */
    push1(K_FINAL_CW0, 0x0000000C);     /* salida = r0 */
    push1(K_FINAL_CW1, 0x00001C80);     /* alfa = r0.a */
    push1(K_SHADER_INPUT, 0);
    push1(K_SHADER_PROG, 0);
    push1(K_BLEND, 0);
    push1(K_ALPHA_TEST, 0);
    push1(K_DITHER, 0);

    st(64);
    for (int i = 0; i < 4; i++) {
        pushv(K_TEXGEN_S + i * 0x10, zero4u, 4);
        push1(K_TEXMATRIX_EN + i * 4, 0);
        push1(K_TEX_CONTROL0 + i * 0x40, 0);
    }
    pushv(K_VTX_FORMAT, vfmt, 16);
    pb_flush();
    hw_invalidate();
    hw.tex = -1;
    hw.blend = -1;
    hw.atest = 0;
    hw.dither = 0;
}

void gpub_init(void) {
    surf = MmAllocateContiguousMemoryEx(VW * VH * 2, 0, 0x03FFAFFF, 0x4000, PAGE_READWRITE | PAGE_WRITECOMBINE);
    if (!surf) fatal("no hay memoria para la VRAM");
    surf_phys = (uint32_t)surf & 0x03FFFFFF;
    for (int i = 0; i < VW * VH; i++) surf[i] = 0;
    memset(shadow, 0, sizeof(shadow));

    /* caché de texturas: hasta 64 páginas de 256 KB, dejando memoria para el juego */
    MM_STATISTICS ms;
    memset(&ms, 0, sizeof(ms));
    ms.Length = sizeof(ms);
    int want = 16;
    if (NT_SUCCESS(MmQueryStatistics(&ms))) {
        uint32_t avail = ms.AvailablePages * 4096u, keep = 24u << 20;
        want = avail > keep ? (int)((avail - keep) / SLOT_BYTES) : 8;
    }
    if (want > NSLOT_MAX) want = NSLOT_MAX;
    if (want < 8) want = 8;
    for (nslots = 0; nslots < want; nslots++) {
        uint32_t *m = MmAllocateContiguousMemoryEx(SLOT_BYTES, 0, 0x03FFAFFF, 0x1000, PAGE_READWRITE | PAGE_WRITECOMBINE);
        if (!m) break;
        slots[nslots].mem = m;
        slots[nslots].phys = (uint32_t)m & 0x03FFFFFF;
    }
    if (nslots < 4) fatal("no hay memoria para las texturas");

    init_state();
}
#endif /* XBOX */
