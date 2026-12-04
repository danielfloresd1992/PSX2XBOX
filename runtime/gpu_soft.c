/* Rasterizador por software de la GPU de PS1, SOLO para el build de PC que
 * usan las pruebas (tests/run_tests.py): allí no hay NV2A.
 * En el Xbox dibuja la NV2A (gpu_nv2a.c) y este archivo no se compila.
 *
 * VRAM de 1024x512 a 16 bits: polígonos (planos, gouraud, texturizados
 * 4/8/15 bits con CLUT), rectángulos, líneas, transferencias y semitransparencia. */
#ifndef XBOX
#include "gpu_backend.h"
#include <stdlib.h>

uint16_t gpu_vram[512 * 1024];
#define VRAM(x, y) gpu_vram[(((y) & 511) << 10) | ((x) & 1023)]

static const int dither_tbl[4][4] = { { -4, 0, -3, 1 }, { 2, -2, 3, -1 }, { -3, 1, -4, 0 }, { 3, -1, 2, -2 } };

void gpub_init(void) {}
void gpub_present(const gpu_display_t *d) { (void)d; }

/* --------------------------------------------------------------- píxeles */
static inline uint16_t blend(uint16_t back, uint16_t front, int abr) {
    int br = back & 31, bg = (back >> 5) & 31, bb = (back >> 10) & 31;
    int fr = front & 31, fg = (front >> 5) & 31, fb = (front >> 10) & 31;
    int r, gg, b;
    switch (abr) {
    case 0: r = (br + fr) >> 1; gg = (bg + fg) >> 1; b = (bb + fb) >> 1; break;
    case 1: r = br + fr; gg = bg + fg; b = bb + fb; break;
    case 2: r = br - fr; gg = bg - fg; b = bb - fb; break;
    default: r = br + (fr >> 2); gg = bg + (fg >> 2); b = bb + (fb >> 2); break;
    }
    if (r < 0) r = 0; if (r > 31) r = 31;
    if (gg < 0) gg = 0; if (gg > 31) gg = 31;
    if (b < 0) b = 0; if (b > 31) b = 31;
    return (uint16_t)(r | (gg << 5) | (b << 10) | (front & 0x8000));
}

static inline void plot(int x, int y, uint16_t c, int semi, int abr) {
    if (x < gpu_env.clip_x1 || x > gpu_env.clip_x2 || y < gpu_env.clip_y1 || y > gpu_env.clip_y2) return;
    uint16_t *p = &VRAM(x, y);
    if (gpu_env.mask_check && (*p & 0x8000)) return;
    if (semi) c = blend(*p, c, abr);
    if (gpu_env.mask_set) c |= 0x8000;
    *p = c;
}

static inline uint16_t tex_fetch(int u, int v, int tpx, int tpy, int tpf, int clx, int cly) {
    u = (u & ~(gpu_env.tw_mx * 8)) | ((gpu_env.tw_ox & gpu_env.tw_mx) * 8);
    v = (v & ~(gpu_env.tw_my * 8)) | ((gpu_env.tw_oy & gpu_env.tw_my) * 8);
    u &= 0xFF; v &= 0xFF;
    switch (tpf) {
    case 0: { uint16_t w = VRAM(tpx + (u >> 2), tpy + v); int idx = (w >> ((u & 3) * 4)) & 0xF; return VRAM(clx + idx, cly); }
    case 1: { uint16_t w = VRAM(tpx + (u >> 1), tpy + v); int idx = (w >> ((u & 1) * 8)) & 0xFF; return VRAM(clx + idx, cly); }
    default: return VRAM(tpx + u, tpy + v);
    }
}

static inline uint16_t rgb8_to_15(int r, int g, int b, int x, int y, int dith) {
    if (dith) { int d = dither_tbl[y & 3][x & 3]; r += d; g += d; b += d; }
    if (r < 0) r = 0; if (r > 255) r = 255;
    if (g < 0) g = 0; if (g > 255) g = 255;
    if (b < 0) b = 0; if (b > 255) b = 255;
    return (uint16_t)((r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10));
}

static inline uint16_t modulate(uint16_t t, int r, int g, int b, int x, int y, int dith) {
    int tr = (t & 31) << 3, tg = ((t >> 5) & 31) << 3, tb = ((t >> 10) & 31) << 3;
    uint16_t c = rgb8_to_15((tr * r) >> 7, (tg * g) >> 7, (tb * b) >> 7, x, y, dith);
    return c | (t & 0x8000);
}

/* ------------------------------------------------------------ triángulos */
static int64_t edge(const gpu_vtx *a, const gpu_vtx *b, int x, int y) {
    return (int64_t)(b->x - a->x) * (y - a->y) - (int64_t)(b->y - a->y) * (x - a->x);
}

void gpub_triangle(const gpu_vtx *a, const gpu_vtx *b, const gpu_vtx *c, const gpu_prim *p) {
    gpu_vtx v0 = *a, v1 = *b, v2 = *c;
    int64_t area = edge(&v0, &v1, v2.x, v2.y);
    if (area == 0) return;
    if (area < 0) { gpu_vtx t = v1; v1 = v2; v2 = t; area = -area; }
    int minx = v0.x, maxx = v0.x, miny = v0.y, maxy = v0.y;
    if (v1.x < minx) minx = v1.x; if (v2.x < minx) minx = v2.x;
    if (v1.x > maxx) maxx = v1.x; if (v2.x > maxx) maxx = v2.x;
    if (v1.y < miny) miny = v1.y; if (v2.y < miny) miny = v2.y;
    if (v1.y > maxy) maxy = v1.y; if (v2.y > maxy) maxy = v2.y;
    if (minx < gpu_env.clip_x1) minx = gpu_env.clip_x1; if (miny < gpu_env.clip_y1) miny = gpu_env.clip_y1;
    if (maxx > gpu_env.clip_x2 + 1) maxx = gpu_env.clip_x2 + 1; if (maxy > gpu_env.clip_y2 + 1) maxy = gpu_env.clip_y2 + 1;
    int dith = gpu_env.dither && (p->gouraud || (p->textured && !p->raw));
    /* regla superior-izquierda: excluir bordes derecho/inferior */
    int bias0 = ((v1.y == v2.y && v1.x > v2.x) || v1.y > v2.y) ? 0 : -1;
    int bias1 = ((v2.y == v0.y && v2.x > v0.x) || v2.y > v0.y) ? 0 : -1;
    int bias2 = ((v0.y == v1.y && v0.x > v1.x) || v0.y > v1.y) ? 0 : -1;
    for (int y = miny; y < maxy; y++) {
        for (int x = minx; x < maxx; x++) {
            int64_t w0 = edge(&v1, &v2, x, y), w1 = edge(&v2, &v0, x, y), w2 = edge(&v0, &v1, x, y);
            if (w0 + bias0 < 0 || w1 + bias1 < 0 || w2 + bias2 < 0) continue;
            int r = v0.r, g = v0.g, bl = v0.b;
            if (p->gouraud) {
                r = (int)((w0 * v0.r + w1 * v1.r + w2 * v2.r) / area);
                g = (int)((w0 * v0.g + w1 * v1.g + w2 * v2.g) / area);
                bl = (int)((w0 * v0.b + w1 * v1.b + w2 * v2.b) / area);
            }
            uint16_t col;
            int semi = p->semi;
            if (p->textured) {
                int u = (int)((w0 * v0.u + w1 * v1.u + w2 * v2.u) / area);
                int v = (int)((w0 * v0.v + w1 * v1.v + w2 * v2.v) / area);
                uint16_t t = tex_fetch(u, v, p->tpx, p->tpy, p->tpf, p->clx, p->cly);
                if (t == 0) continue;               /* texel 0 = transparente */
                semi = semi && (t & 0x8000);
                col = p->raw ? t : modulate(t, r, g, bl, x, y, dith);
            } else {
                col = rgb8_to_15(r, g, bl, x, y, dith);
            }
            plot(x, y, col, semi, p->abr);
        }
    }
}

/* ------------------------------------------------------- sprites y líneas */
void gpub_rect(int x, int y, int w, int h, int u0, int v0, uint32_t rgb, const gpu_prim *p, int flip_x, int flip_y) {
    int r = rgb & 0xFF, g = (rgb >> 8) & 0xFF, b = (rgb >> 16) & 0xFF;
    for (int j = 0; j < h; j++) {
        for (int i = 0; i < w; i++) {
            int px = x + i, py = y + j;
            uint16_t col;
            int s = p->semi;
            if (p->textured) {
                int u = flip_x ? (u0 - i) : (u0 + i);
                int v = flip_y ? (v0 - j) : (v0 + j);
                uint16_t t = tex_fetch(u, v, p->tpx, p->tpy, p->tpf, p->clx, p->cly);
                if (t == 0) continue;
                s = s && (t & 0x8000);
                col = p->raw ? t : modulate(t, r, g, b, px, py, 0);
            } else col = rgb8_to_15(r, g, b, px, py, 0);
            plot(px, py, col, s, p->abr);
        }
    }
}

void gpub_line(const gpu_vtx *a, const gpu_vtx *b, int semi, int abr, int gour) {
    int x0 = a->x, y0 = a->y, x1 = b->x, y1 = b->y;
    int dx = abs(x1 - x0), dy = abs(y1 - y0);
    int steps = dx > dy ? dx : dy;
    for (int i = 0; i <= steps; i++) {
        int x = steps ? x0 + (x1 - x0) * i / steps : x0;
        int y = steps ? y0 + (y1 - y0) * i / steps : y0;
        int r = a->r, g = a->g, bl = a->b;
        if (gour && steps) { r = a->r + (b->r - a->r) * i / steps; g = a->g + (b->g - a->g) * i / steps; bl = a->b + (b->b - a->b) * i / steps; }
        plot(x, y, rgb8_to_15(r, g, bl, x, y, gpu_env.dither && gour), semi, abr);
    }
}

/* ---------------------------------------------------------- transferencias */
void gpub_fill(int x, int y, int w, int h, uint32_t rgb) {
    uint16_t col = rgb8_to_15(rgb & 0xFF, (rgb >> 8) & 0xFF, (rgb >> 16) & 0xFF, 0, 0, 0);
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) VRAM(x + i, y + j) = col;
}

void gpub_copy(int sx, int sy, int dx, int dy, int w, int h) {
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) {
        uint16_t px = VRAM(sx + i, sy + j);
        uint16_t *d = &VRAM(dx + i, dy + j);
        if (gpu_env.mask_check && (*d & 0x8000)) continue;
        *d = px | (gpu_env.mask_set ? 0x8000 : 0);
    }
}

void gpub_write(int x, int y, int w, int h, const uint16_t *src) {
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) {
        uint16_t *d = &VRAM(x + i, y + j);
        if (!(gpu_env.mask_check && (*d & 0x8000))) *d = src[j * w + i] | (gpu_env.mask_set ? 0x8000 : 0);
    }
}

void gpub_read(int x, int y, int w, int h, uint16_t *dst) {
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) dst[j * w + i] = VRAM(x + i, y + j);
}
#endif /* !XBOX */
