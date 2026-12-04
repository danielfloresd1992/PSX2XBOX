/* GPU de PlayStation: procesador de comandos GP0/GP1.
 *
 * Lee lo que envía el juego (polígonos, sprites, líneas, rellenos y
 * transferencias de VRAM), mantiene el estado de dibujo y de pantalla, y pasa
 * las primitivas ya decodificadas al backend que dibuja (gpu_backend.h):
 * la NV2A en el Xbox, o el rasterizador de PC en las pruebas. */
#include "gpu_backend.h"
#include <stdlib.h>

gpu_env_t gpu_env;

static struct {
    /* modo de dibujo (E1) */
    int tpx, tpy, abr, tpf, draw_disp, flip_x, flip_y;
    /* offset de dibujo (E5) */
    int ox, oy;
    /* pantalla */
    int disp_x, disp_y, h1, h2, v1, v2, mode, disp_off, dma_dir;
    int irq;
    /* FIFO de comandos */
    uint32_t fifo[16];
    int fifo_n, need;
    /* transferencia CPU->VRAM / VRAM->CPU */
    int xfer_w, xfer_h, xfer_x, xfer_y, xfer_i, xfer_total, xfer_mode; /* 1 = escritura, 2 = lectura */
    uint32_t read_latch;
    /* polilínea */
    int polyline, pl_gour, pl_semi, pl_want_color;
    uint32_t pl_xy, pl_color, pl_pcolor;
} G;

/* píxeles de la transferencia en curso (formato PS1) */
static uint16_t xfer_buf[1024 * 512];

/* Escribe lo recibido de una transferencia CPU->VRAM interrumpida (solo filas completas) */
static void xfer_abort(void) {
    if (G.xfer_mode == 1 && G.xfer_w > 0) {
        int rows = G.xfer_i / G.xfer_w;
        if (rows > 0) gpub_write(G.xfer_x, G.xfer_y, G.xfer_w, rows, xfer_buf);
    }
    G.xfer_mode = 0;
}

void gpu_reset(void) {
    xfer_abort();
    memset(&G, 0, sizeof(G));
    memset(&gpu_env, 0, sizeof(gpu_env));
    gpu_env.clip_x2 = 1023; gpu_env.clip_y2 = 511;
    G.disp_off = 1;
    G.h1 = 0x200; G.h2 = 0xC00; G.v1 = 0x10; G.v2 = 0x100;
}

/* ------------------------------------------------------------- comandos */
static int sext11(uint32_t v) { return ((int32_t)(v << 21)) >> 21; }

static void set_drawmode(uint32_t v) {
    G.tpx = (v & 15) * 64;
    G.tpy = ((v >> 4) & 1) * 256;
    G.abr = (v >> 5) & 3;
    G.tpf = (v >> 7) & 3;
    gpu_env.dither = (v >> 9) & 1;
    G.draw_disp = (v >> 10) & 1;
    G.flip_x = (v >> 12) & 1;
    G.flip_y = (v >> 13) & 1;
}

static void tri(const gpu_vtx *a, const gpu_vtx *b, const gpu_vtx *c, const gpu_prim *p) {
    /* el hardware descarta los polígonos de más de 1023x511 */
    if (abs(a->x - b->x) > 1023 || abs(b->x - c->x) > 1023 || abs(c->x - a->x) > 1023) return;
    if (abs(a->y - b->y) > 511 || abs(b->y - c->y) > 511 || abs(c->y - a->y) > 511) return;
    gpub_triangle(a, b, c, p);
}

static void line(int x0, int y0, uint32_t c0, int x1, int y1, uint32_t c1, int semi, int gour) {
    if (abs(x1 - x0) > 1023 || abs(y1 - y0) > 511) return;
    gpu_vtx a = { x0, y0, (int)(c0 & 0xFF), (int)((c0 >> 8) & 0xFF), (int)((c0 >> 16) & 0xFF), 0, 0 };
    gpu_vtx b = { x1, y1, (int)(c1 & 0xFF), (int)((c1 >> 8) & 0xFF), (int)((c1 >> 16) & 0xFF), 0, 0 };
    if (!gour) { b.r = a.r; b.g = a.g; b.b = a.b; }
    gpub_line(&a, &b, semi, G.abr, gour);
}

static void cmd_polygon(const uint32_t *c) {
    uint32_t op = c[0] >> 24;
    int quad = (op >> 3) & 1, tex = (op >> 2) & 1, gour = (op >> 4) & 1;
    gpu_prim p = { tex, (int)(op & 1), (int)((op >> 1) & 1), gour, G.tpx, G.tpy, G.tpf, G.abr, 0, 0 };
    int nv = quad ? 4 : 3;
    gpu_vtx v[4];
    int k = 1;
    for (int i = 0; i < nv; i++) {
        uint32_t col = (gour && i > 0) ? c[k++] : c[0];
        v[i].r = col & 0xFF; v[i].g = (col >> 8) & 0xFF; v[i].b = (col >> 16) & 0xFF;
        uint32_t xy = c[k++];
        v[i].x = sext11(xy) + G.ox; v[i].y = sext11(xy >> 16) + G.oy;
        v[i].u = v[i].v = 0;
        if (tex) {
            uint32_t uv = c[k++];
            v[i].u = uv & 0xFF; v[i].v = (uv >> 8) & 0xFF;
            if (i == 0) { p.clx = ((uv >> 16) & 0x3F) * 16; p.cly = (uv >> 22) & 0x1FF; }
            if (i == 1) {
                uint32_t tp = uv >> 16;
                p.tpx = (tp & 15) * 64; p.tpy = ((tp >> 4) & 1) * 256;
                p.abr = (tp >> 5) & 3; p.tpf = (tp >> 7) & 3;
                /* la página del polígono también actualiza el modo de dibujo */
                G.tpx = p.tpx; G.tpy = p.tpy; G.abr = p.abr; G.tpf = p.tpf;
            }
        }
    }
    if (!gour) for (int i = 1; i < nv; i++) { v[i].r = v[0].r; v[i].g = v[0].g; v[i].b = v[0].b; }
    tri(&v[0], &v[1], &v[2], &p);
    if (quad) tri(&v[1], &v[2], &v[3], &p);
}

static int poly_words(uint32_t op) {
    int quad = (op >> 3) & 1, tex = (op >> 2) & 1, gour = (op >> 4) & 1;
    int nv = quad ? 4 : 3;
    return 1 + nv * (1 + tex) + (gour ? nv - 1 : 0);
}

static void cmd_rect(const uint32_t *c) {
    uint32_t op = c[0] >> 24;
    int tex = (op >> 2) & 1, semi = (op >> 1) & 1, raw = op & 1, siz = (op >> 3) & 3;
    int k = 1;
    uint32_t xy = c[k++];
    int x = sext11(xy) + G.ox, y = sext11(xy >> 16) + G.oy;
    int u0 = 0, v0 = 0, clx = 0, cly = 0;
    if (tex) { uint32_t uv = c[k++]; u0 = uv & 0xFF; v0 = (uv >> 8) & 0xFF; clx = ((uv >> 16) & 0x3F) * 16; cly = (uv >> 22) & 0x1FF; }
    int w, h;
    if (siz == 0) { w = c[k] & 0x3FF; h = (c[k] >> 16) & 0x1FF; }
    else if (siz == 1) w = h = 1;
    else if (siz == 2) w = h = 8;
    else w = h = 16;
    if (w <= 0 || h <= 0) return;
    gpu_prim p = { tex, raw, semi, 0, G.tpx, G.tpy, G.tpf, G.abr, clx, cly };
    gpub_rect(x, y, w, h, u0, v0, c[0] & 0xFFFFFF, &p, G.flip_x, G.flip_y);
}

static int rect_words(uint32_t op) {
    int tex = (op >> 2) & 1, siz = (op >> 3) & 3;
    return 2 + tex + (siz == 0 ? 1 : 0);
}

static void execute(void) {
    uint32_t *c = G.fifo;
    uint32_t op = c[0] >> 24;
    if (op == 0x02) {            /* relleno rápido: ignora recorte y máscara */
        int x = c[1] & 0x3F0, y = (c[1] >> 16) & 0x1FF;
        int w = ((c[2] & 0x3FF) + 15) & ~15, h = (c[2] >> 16) & 0x1FF;
        if (w > 0 && h > 0) gpub_fill(x, y, w, h, c[0] & 0xFFFFFF);
    } else if (op >= 0x20 && op < 0x40) {
        cmd_polygon(c);
    } else if (op >= 0x40 && op < 0x60) {
        int gour = (op >> 4) & 1, semi = (op >> 1) & 1;
        uint32_t c1 = gour ? c[2] : c[0];
        uint32_t xy1 = gour ? c[3] : c[2];
        line(sext11(c[1]) + G.ox, sext11(c[1] >> 16) + G.oy, c[0],
             sext11(xy1) + G.ox, sext11(xy1 >> 16) + G.oy, c1, semi, gour);
    } else if (op >= 0x60 && op < 0x80) {
        cmd_rect(c);
    } else if (op >= 0x80 && op < 0xA0) {   /* VRAM -> VRAM */
        int sx = c[1] & 0x3FF, sy = (c[1] >> 16) & 0x1FF, dx = c[2] & 0x3FF, dy = (c[2] >> 16) & 0x1FF;
        int w = ((c[3] - 1) & 0x3FF) + 1, h = (((c[3] >> 16) - 1) & 0x1FF) + 1;
        gpub_copy(sx, sy, dx, dy, w, h);
    } else if (op >= 0xA0 && op < 0xE0) {   /* inicio de transferencia CPU<->VRAM */
        G.xfer_x = c[1] & 0x3FF; G.xfer_y = (c[1] >> 16) & 0x1FF;
        G.xfer_w = ((c[2] - 1) & 0x3FF) + 1; G.xfer_h = (((c[2] >> 16) - 1) & 0x1FF) + 1;
        G.xfer_i = 0; G.xfer_total = G.xfer_w * G.xfer_h;
        if (op < 0xC0) {
            G.xfer_mode = 1;
        } else {
            gpub_read(G.xfer_x, G.xfer_y, G.xfer_w, G.xfer_h, xfer_buf);
            G.xfer_mode = 2;
        }
    } else {
        switch (op) {
        case 0x1F: G.irq = 1; hw_irq(IRQ_GPU); break;
        case 0xE1: set_drawmode(c[0]); break;
        case 0xE2:
            gpu_env.tw_mx = c[0] & 31; gpu_env.tw_my = (c[0] >> 5) & 31;
            gpu_env.tw_ox = (c[0] >> 10) & 31; gpu_env.tw_oy = (c[0] >> 15) & 31;
            break;
        case 0xE3: gpu_env.clip_x1 = c[0] & 0x3FF; gpu_env.clip_y1 = (c[0] >> 10) & 0x1FF; break;
        case 0xE4: gpu_env.clip_x2 = c[0] & 0x3FF; gpu_env.clip_y2 = (c[0] >> 10) & 0x1FF; break;
        case 0xE5: G.ox = sext11(c[0]); G.oy = sext11(c[0] >> 11); break;
        case 0xE6: gpu_env.mask_set = c[0] & 1; gpu_env.mask_check = (c[0] >> 1) & 1; break;
        default: break;
        }
    }
}

static int words_for(uint32_t op) {
    if (op == 0x02) return 3;
    if (op >= 0x20 && op < 0x40) return poly_words(op);
    if (op >= 0x40 && op < 0x60) return ((op >> 4) & 1) ? 4 : 3;
    if (op >= 0x60 && op < 0x80) return rect_words(op);
    if (op >= 0x80 && op < 0xA0) return 4;
    if (op >= 0xA0 && op < 0xE0) return 3;
    return 1;
}

void gpu_write_gp0(uint32_t v) {
    if (G.xfer_mode == 1) {   /* datos de una transferencia CPU -> VRAM */
        for (int k = 0; k < 2 && G.xfer_i < G.xfer_total; k++)
            xfer_buf[G.xfer_i++] = (uint16_t)(v >> (k * 16));
        if (G.xfer_i >= G.xfer_total) {
            gpub_write(G.xfer_x, G.xfer_y, G.xfer_w, G.xfer_h, xfer_buf);
            G.xfer_mode = 0;
        }
        return;
    }
    if (G.polyline == 2) { G.pl_xy = v; G.polyline = 1; G.pl_want_color = G.pl_gour; return; }
    if (G.polyline) {          /* polilínea: hasta el terminador 5xxx5xxx */
        if ((v & 0xF000F000u) == 0x50005000u) { G.polyline = 0; return; }
        if (G.pl_gour && G.pl_want_color) { G.pl_color = v; G.pl_want_color = 0; return; }
        line(sext11(G.pl_xy) + G.ox, sext11(G.pl_xy >> 16) + G.oy, G.pl_pcolor,
             sext11(v) + G.ox, sext11(v >> 16) + G.oy, G.pl_color, G.pl_semi, G.pl_gour);
        G.pl_xy = v; G.pl_pcolor = G.pl_color; G.pl_want_color = G.pl_gour;
        return;
    }
    if (G.fifo_n == 0) {
        uint32_t op = v >> 24;
        G.need = words_for(op);
        if (op >= 0x40 && op < 0x60 && (op & 0x08)) {   /* polilínea */
            G.pl_gour = (op >> 4) & 1; G.pl_semi = (op >> 1) & 1;
            G.pl_color = G.pl_pcolor = v & 0xFFFFFF;
            G.fifo_n = 0;
            G.polyline = 2;   /* esperando el primer vértice */
            return;
        }
    }
    G.fifo[G.fifo_n++] = v;
    if (G.fifo_n >= G.need) {
        execute();
        G.fifo_n = 0;
    }
}

void gpu_write_gp1(uint32_t v) {
    uint32_t op = (v >> 24) & 0x3F;
    switch (op) {
    case 0x00: gpu_reset(); break;
    case 0x01: xfer_abort(); G.fifo_n = 0; G.polyline = 0; break;
    case 0x02: G.irq = 0; break;
    case 0x03: G.disp_off = v & 1; break;
    case 0x04: G.dma_dir = v & 3; break;
    case 0x05: G.disp_x = v & 0x3FE; G.disp_y = (v >> 10) & 0x1FF; break;
    case 0x06: G.h1 = v & 0xFFF; G.h2 = (v >> 12) & 0xFFF; break;
    case 0x07: G.v1 = v & 0x3FF; G.v2 = (v >> 10) & 0x3FF; break;
    case 0x08: G.mode = v & 0xFF; break;
    case 0x10: case 0x11: case 0x12: case 0x13: case 0x14: case 0x15: case 0x16: case 0x17:
    case 0x18: case 0x19: case 0x1A: case 0x1B: case 0x1C: case 0x1D: case 0x1E: case 0x1F:
        switch (v & 7) {
        case 2: G.read_latch = gpu_env.tw_mx | (gpu_env.tw_my << 5) | (gpu_env.tw_ox << 10) | (gpu_env.tw_oy << 15); break;
        case 3: G.read_latch = gpu_env.clip_x1 | (gpu_env.clip_y1 << 10); break;
        case 4: G.read_latch = gpu_env.clip_x2 | (gpu_env.clip_y2 << 10); break;
        case 5: G.read_latch = (G.ox & 0x7FF) | ((G.oy & 0x7FF) << 11); break;
        case 7: G.read_latch = 2; break;
        default: break;
        }
        break;
    default: break;
    }
}

uint32_t gpu_read(void) {
    if (G.xfer_mode == 2) {
        uint32_t r = 0;
        for (int k = 0; k < 2 && G.xfer_i < G.xfer_total; k++)
            r |= (uint32_t)xfer_buf[G.xfer_i++] << (k * 16);
        if (G.xfer_i >= G.xfer_total) G.xfer_mode = 0;
        return r;
    }
    return G.read_latch;
}

extern int hw_vblank_odd;
uint32_t gpu_status(void) {
    uint32_t s = 0;
    s |= (G.tpx / 64) | ((G.tpy / 256) << 4) | (G.abr << 5) | (G.tpf << 7) | (gpu_env.dither << 9) | (G.draw_disp << 10);
    s |= (gpu_env.mask_set << 11) | (gpu_env.mask_check << 12);
    s |= 1u << 13;
    s |= ((G.mode >> 6) & 1) << 16;
    s |= (G.mode & 3) << 17;
    s |= ((G.mode >> 2) & 1) << 19;
    s |= ((G.mode >> 3) & 1) << 20;
    s |= ((G.mode >> 4) & 1) << 21;
    s |= ((G.mode >> 5) & 1) << 22;
    s |= (uint32_t)G.disp_off << 23;
    s |= (uint32_t)G.irq << 24;
    s |= 1u << 26;                                   /* listo para comando */
    s |= (uint32_t)(G.xfer_mode == 2) << 27;         /* listo para enviar VRAM */
    s |= 1u << 28;                                   /* listo para DMA */
    s |= (uint32_t)G.dma_dir << 29;
    if (G.dma_dir == 1 || G.dma_dir == 2) s |= 1u << 25;
    else if (G.dma_dir == 3) s |= (uint32_t)(G.xfer_mode == 2) << 25;
    s |= (uint32_t)hw_vblank_odd << 31;
    return s;
}

void gpu_get_display(gpu_display_t *d) {
    static const int widths[4] = { 256, 320, 512, 640 };
    d->x = G.disp_x; d->y = G.disp_y;
    d->w = (G.mode & 0x40) ? 368 : widths[G.mode & 3];
    d->pal = (G.mode >> 3) & 1;
    int lines = G.v2 - G.v1;
    if (lines <= 0 || lines > 288) lines = d->pal ? 256 : 240;
    if ((G.mode & 0x24) == 0x24) lines *= 2;    /* entrelazado 480 líneas */
    d->h = lines;
    d->rgb24 = (G.mode >> 4) & 1;
    d->enabled = !G.disp_off;
}
