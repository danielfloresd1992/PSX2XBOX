/* Interfaz entre el procesador de comandos de la GPU de PlayStation (gpu.c)
 * y quien dibuja de verdad:
 *   - gpu_nv2a.c: la GPU NV2A del Xbox, por hardware (solo en el build de Xbox)
 *   - gpu_soft.c: rasterizador en C, solo para las pruebas en PC (allí no hay NV2A)
 *
 * gpu.c lee los comandos GP0/GP1 que envía el juego, mantiene el estado y
 * llama a estas funciones con primitivas ya decodificadas (coordenadas de
 * VRAM con el offset de dibujo aplicado). */
#ifndef GPU_BACKEND_H
#define GPU_BACKEND_H

#include "psxrt.h"

/* Estado de dibujo vigente (lo mantiene gpu.c) */
typedef struct {
    int clip_x1, clip_y1, clip_x2, clip_y2;  /* área de dibujo (E3/E4), inclusiva */
    int dither;                              /* tramado 24 -> 15 bits (E1 bit 9) */
    int mask_set, mask_check;                /* bit de máscara (E6) */
    int tw_mx, tw_my, tw_ox, tw_oy;          /* ventana de textura (E2), en bloques de 8 texels */
} gpu_env_t;
extern gpu_env_t gpu_env;

/* Vértice: posición en VRAM, color 0-255 y coordenadas de textura 0-255 */
typedef struct { int x, y, r, g, b, u, v; } gpu_vtx;

/* Atributos de una primitiva */
typedef struct {
    int textured, raw, semi, gouraud;
    int tpx, tpy, tpf, abr;   /* página de textura: x (múltiplo de 64), y (0/256), bits (0=4, 1=8, 2=15), mezcla */
    int clx, cly;             /* paleta (CLUT) para texturas de 4/8 bits */
} gpu_prim;

void gpub_init(void);
void gpub_triangle(const gpu_vtx *v0, const gpu_vtx *v1, const gpu_vtx *v2, const gpu_prim *p);
/* Rectángulo (sprite): esquina, tamaño, UV de la esquina, color 0x00BBGGRR y volteo */
void gpub_rect(int x, int y, int w, int h, int u0, int v0, uint32_t rgb, const gpu_prim *p, int flip_x, int flip_y);
void gpub_line(const gpu_vtx *a, const gpu_vtx *b, int semi, int abr, int gouraud);
/* Relleno rápido (GP0 02): ignora área de dibujo y máscara */
void gpub_fill(int x, int y, int w, int h, uint32_t rgb);
/* Transferencias de VRAM en formato PS1 (bit 15 = máscara, B-G-R de 5 bits) */
void gpub_copy(int sx, int sy, int dx, int dy, int w, int h);
void gpub_write(int x, int y, int w, int h, const uint16_t *src);   /* aplica mask_set/mask_check */
void gpub_read(int x, int y, int w, int h, uint16_t *dst);
/* Presenta en pantalla la zona visible de la VRAM (en cada VBlank) */
void gpub_present(const gpu_display_t *d);

#endif
