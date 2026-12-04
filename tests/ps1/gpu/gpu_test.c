/* Prueba de GPU + GTE: cubo 3D girando con caras gouraud y texturizadas,
   ordering table por DMA6, envío por DMA2 (lista enlazada), doble búfer. */
#include "../sdk/psx.h"

#define MTC2(rd, v) do { register u32 _v asm("t0") = (u32)(v); asm volatile(".word %1\n nop" :: "r"(_v), "i"(0x48800000 | (8 << 16) | ((rd) << 11))); } while (0)
#define CTC2(rd, v) do { register u32 _v asm("t0") = (u32)(v); asm volatile(".word %1\n nop" :: "r"(_v), "i"(0x48C00000 | (8 << 16) | ((rd) << 11))); } while (0)
#define MFC2(rd) ({ register u32 _v asm("t0"); asm volatile(".word %1\n nop" : "=r"(_v) : "i"(0x48000000 | (8 << 16) | ((rd) << 11))); _v; })
#define GTE_CMD(c) asm volatile("nop\n .word %0\n nop\n nop" :: "i"(0x4A000000 | (c)))
#define RTPT  0x0280030
#define NCLIP 0x1400006
#define AVSZ4 0x168002E

/* seno en punto fijo 4.12 con tabla de 64 entradas por cuadrante */
static const s16 sin_tab[65] = {
    0,101,201,301,401,501,601,700,799,897,995,1092,1189,1285,1380,1474,1567,1660,1751,1842,1931,2019,
    2106,2191,2276,2359,2440,2520,2598,2675,2751,2824,2896,2967,3035,3102,3166,3229,3290,3349,3406,3461,
    3513,3564,3612,3659,3703,3745,3784,3822,3857,3889,3920,3948,3973,3996,4017,4036,4052,4065,4076,4085,
    4091,4095,4096 };
static int isin(int a) { a &= 255; if (a < 64) return sin_tab[a]; if (a < 128) return sin_tab[128 - a]; if (a < 192) return -sin_tab[a - 128]; return -sin_tab[256 - a]; }
static int icos(int a) { return isin(a + 64); }

static void gp0(u32 v) { while (!(GP1 & 0x04000000)) ; GP0 = v; }

#define OT_LEN 256
static u32 ot[2][OT_LEN];
static u32 prims[2][4096];
static u32 *pp;

static const s16 cube[8][3] = {
    {-100,-100,-100},{100,-100,-100},{-100,100,-100},{100,100,-100},
    {-100,-100,100},{100,-100,100},{-100,100,100},{100,100,100} };
/* caras como quads (v0,v1,v2,v3) en orden de la GPU: 0-1-2 y 1-2-3 */
static const u8 faces[6][4] = { {0,1,2,3},{5,4,7,6},{4,0,6,2},{1,5,3,7},{4,5,0,1},{2,3,6,7} };
static const u32 face_col[6] = { 0x3030F0, 0x30F030, 0xF03030, 0xF0F030, 0x30F0F0, 0xF030F0 };

static void add_prim(int buf, int z, int words) {
    if (z < 0) z = 0; if (z >= OT_LEN) z = OT_LEN - 1;
    pp[0] = (words << 24) | (ot[buf][z] & 0xFFFFFF);
    ot[buf][z] = (u32)pp & 0xFFFFFF;
    pp += words + 1;
}

static void upload_texture(void) {
    /* textura 4 bits 16x16 (damero con círculo) en x=640,y=0 y su CLUT en (640,256) */
    gp0(0xA0000000); gp0((0 << 16) | 640); gp0((16 << 16) | 4);
    for (int y = 0; y < 16; y++) {
        u32 w0 = 0, w1 = 0;
        for (int x = 0; x < 16; x++) {
            int dx = x - 8, dy = y - 8;
            int idx = (dx*dx + dy*dy < 36) ? 3 : (((x >> 2) ^ (y >> 2)) & 1) ? 1 : 2;
            if (x < 8) w0 |= idx << (x * 4); else w1 |= idx << ((x - 8) * 4);
        }
        gp0(w0); gp0(w1);
    }
    gp0(0xA0000000); gp0((256 << 16) | 640); gp0((1 << 16) | 16);
    u16 clut[16] = { 0, 0x7FFF, 0x4210, 0x001F | (0x10 << 5), };
    for (int i = 0; i < 16; i += 2) gp0(clut[i] | (clut[i + 1] << 16));
}

static void set_draw_env(int buf) {
    int y = buf ? 240 : 0;
    gp0(0xE1000000 | 0x200 | 0x400 | (640 / 64));      /* dither, dibujar en pantalla, tpage x=640 */
    gp0(0xE3000000 | (y << 10) | 0);
    gp0(0xE4000000 | ((y + 239) << 10) | 319);
    gp0(0xE5000000 | ((y + 120) << 11) | 160);
}

int main(void) {
    int frame = 0, buf = 0;
    GP1 = 0x00000000;                 /* reset */
    GP1 = 0x08000001;                 /* 320x240 NTSC 15 bits */
    GP1 = 0x06C60260;                 /* rango horizontal */
    GP1 = 0x07042018;                 /* rango vertical */
    GP1 = 0x05000000;                 /* inicio de pantalla (0,0) */
    GP1 = 0x03000000;                 /* pantalla encendida */
    GP1 = 0x04000002;                 /* DMA CPU->GPU */
    DPCR |= 0x08000800;               /* habilitar DMA2 y DMA6 */
    upload_texture();
    /* GTE: pantalla, proyección, Z medio */
    CTC2(24, 0); CTC2(25, 0); CTC2(26, 260); CTC2(29, OT_LEN * 0x1000 / 3 / 0x400 / 4); CTC2(30, OT_LEN * 0x1000 / 4 / 0x400 / 4);
    I_MASK = 0;
    printf("prueba de GPU: inicio\n");
    for (;;) {
        int a = frame * 2, b = frame * 3;
        int ca = icos(a), sa = isin(a), cb = icos(b), sb = isin(b);
        /* rotación Y(a) * X(b) en 4.12 */
        s16 m[9] = {
            (s16)ca, (s16)((sa * sb) >> 12), (s16)((sa * cb) >> 12),
            0, (s16)cb, (s16)-sb,
            (s16)-sa, (s16)((ca * sb) >> 12), (s16)((ca * cb) >> 12) };
        CTC2(0, (u16)m[0] | ((u32)(u16)m[1] << 16));
        CTC2(1, (u16)m[2] | ((u32)(u16)m[3] << 16));
        CTC2(2, (u16)m[4] | ((u32)(u16)m[5] << 16));
        CTC2(3, (u16)m[6] | ((u32)(u16)m[7] << 16));
        CTC2(4, (u16)m[8]);
        CTC2(5, 0); CTC2(6, 0); CTC2(7, 450);

        /* limpiar OT con DMA6 */
        DMA_MADR(6) = (u32)&ot[buf][OT_LEN - 1]; DMA_BCR(6) = OT_LEN; DMA_CHCR(6) = 0x11000002;
        pp = prims[buf];

        for (int f = 0; f < 6; f++) {
            const u8 *q = faces[f];
            MTC2(0, (u16)cube[q[0]][0] | ((u32)(u16)cube[q[0]][1] << 16)); MTC2(1, cube[q[0]][2]);
            MTC2(2, (u16)cube[q[1]][0] | ((u32)(u16)cube[q[1]][1] << 16)); MTC2(3, cube[q[1]][2]);
            MTC2(4, (u16)cube[q[2]][0] | ((u32)(u16)cube[q[2]][1] << 16)); MTC2(5, cube[q[2]][2]);
            GTE_CMD(RTPT);
            GTE_CMD(NCLIP);
            s32 nc = (s32)MFC2(24);
            if (nc <= 0) continue;                  /* cara trasera */
            u32 s0 = MFC2(12), s1 = MFC2(13), s2 = MFC2(14);
            MTC2(0, (u16)cube[q[3]][0] | ((u32)(u16)cube[q[3]][1] << 16)); MTC2(1, cube[q[3]][2]);
            asm volatile(".word 0x4A180001\n nop\n nop");   /* RTPS del 4º vértice */
            u32 s3 = MFC2(14);
            GTE_CMD(AVSZ4);
            int z = (int)MFC2(7);
            if (f & 1) {
                /* quad texturizado (modulado) */
                pp[1] = 0x2C808080; pp[2] = s0; pp[3] = (((256 << 6) | (640 / 16)) << 16) | 0x0000;
                pp[4] = s1; pp[5] = ((640 / 64) << 16) | 0x000F;
                pp[6] = s2; pp[7] = 0x0F00; pp[8] = s3; pp[9] = 0x0F0F;
                add_prim(buf, z, 9);
            } else {
                /* quad gouraud */
                u32 c = face_col[f];
                pp[1] = 0x38000000 | c; pp[2] = s0; pp[3] = 0xFFFFFF & (c ^ 0x808080); pp[4] = s1;
                pp[5] = 0x202020; pp[6] = s2; pp[7] = 0xFFFFFF; pp[8] = s3;
                add_prim(buf, z, 8);
            }
        }
        /* esperar VBlank */
        while (!(I_STAT & 1)) ;
        I_STAT = ~1u;
        /* mostrar el búfer recién terminado y dibujar el nuevo */
        GP1 = 0x05000000 | ((buf ? 240 : 0) << 10);
        buf ^= 1;
        set_draw_env(buf);
        gp0(0x02101030); gp0((buf ? 240 : 0) << 16); gp0((240 << 16) | 320);   /* fondo */
        /* triángulo flat semitransparente y rectángulo como referencia */
        gp0(0x22FF8000); gp0((u32)(u16)-150 | ((u32)(u16)-110 << 16)); gp0((u16)-60 | ((u32)(u16)-110 << 16)); gp0((u16)-105 | ((u32)(u16)-40 << 16));
        gp0(0x60FFFFFF); gp0((u16)100 | ((u32)(u16)80 << 16)); gp0((20 << 16) | 50);
        DMA_MADR(2) = (u32)&ot[buf ^ 1][OT_LEN - 1] & 0xFFFFFF;
        DMA_BCR(2) = 0; DMA_CHCR(2) = 0x01000401;
        frame++;
        if (frame == 2) printf("prueba de GPU: primer cuadro enviado\n");
    }
    return 0;
}
