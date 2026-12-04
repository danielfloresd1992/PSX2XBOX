/* MDEC: el descompresor de vídeo de la PS1 (los vídeos STR).
 *
 * El juego descomprime el Huffman de cada fotograma con la CPU (DecDCTvlc)
 * y manda al MDEC los coeficientes por DMA0; el MDEC hace la cuantización
 * inversa, la IDCT y la conversión YUV -> RGB, y devuelve los píxeles por
 * DMA1 en macrobloques de 16x16 (15 o 24 bits) o bloques de 8x8 en gris
 * (4 u 8 bits). El juego los copia después a la VRAM con LoadImage.
 *
 * Registros: 1F801820h (comando / datos de salida), 1F801824h (control / estado).
 * Se decodifica un macrobloque cada vez que hace falta sacar datos. */
#include "psxrt.h"

static const uint8_t zigzag[64] = {
     0,  1,  5,  6, 14, 15, 27, 28,
     2,  4,  7, 13, 16, 26, 29, 42,
     3,  8, 12, 17, 25, 30, 41, 43,
     9, 11, 18, 24, 31, 40, 44, 53,
    10, 19, 23, 32, 39, 45, 52, 54,
    20, 22, 33, 38, 46, 51, 55, 60,
    21, 34, 37, 47, 50, 56, 59, 61,
    35, 36, 48, 49, 57, 58, 62, 63,
};
static uint8_t zagzig[64];               /* orden de llegada -> posición en el bloque */

static uint8_t iq_y[64], iq_uv[64];      /* tablas de cuantización (en orden de llegada) */
static int32_t idct_k[64];               /* tabla de escala de la IDCT / 8 */

static uint32_t cmd = 0;                 /* comando en curso */
static uint32_t param[0x10000];          /* sus palabras de parámetros */
static uint32_t n_param, n_need;
static uint32_t hw_pos, hw_total;        /* lectura de los datos, en medias palabras */
static int decoding;                     /* comando 1 con todos los datos y macrobloques por sacar */
static uint32_t ctrl;
static int cur_block = 4;

static uint32_t out[192];                /* salida de un macrobloque (24 bits: 16x16x3 bytes) */
static int out_len, out_pos;

void mdec_reset(void) {
    for (int i = 0; i < 64; i++) zagzig[zigzag[i]] = (uint8_t)i;
    cmd = 0; n_param = n_need = 0; hw_pos = hw_total = 0;
    decoding = 0; ctrl = 0; cur_block = 4;
    out_len = out_pos = 0;
}

static inline uint32_t hw_at(uint32_t i) { return (param[i >> 1] >> ((i & 1) * 16)) & 0xFFFF; }
static inline int sext10(uint32_t v) { return (int)((v & 0x3FF) ^ 0x200) - 0x200; }

/* Resultado de la IDCT: 9 bits con signo, saturado a 8 bits con signo */
static inline int clamp9s8(int v) {
    v = (int)(((unsigned)v & 0x1FF) ^ 0x100) - 0x100;
    return v < -128 ? -128 : v > 127 ? 127 : v;
}
static inline int clamp_s8(int v) { return v < -128 ? -128 : v > 127 ? 127 : v; }

/* IDCT 8x8 en dos pasadas (cada una transpone), como el hardware */
static void idct(int16_t *blk) {
    int32_t tmp[64];
    for (int y = 0; y < 8; y++) {
        const int16_t *row = &blk[y * 8];
        int nz = 0;
        for (int z = 0; z < 8; z++) nz |= row[z];
        for (int x = 0; x < 8; x++) {
            int32_t s = 0;
            if (nz) for (int z = 0; z < 8; z++) s += row[z] * idct_k[x + z * 8];
            tmp[x * 8 + y] = nz ? (s + 0xFFF) >> 13 : 0;
        }
    }
    for (int y = 0; y < 8; y++) {
        const int32_t *row = &tmp[y * 8];
        for (int x = 0; x < 8; x++) {
            int32_t s = 0;
            for (int z = 0; z < 8; z++) s += row[z] * idct_k[x + z * 8];
            blk[x * 8 + y] = (int16_t)clamp9s8((s + 0xFFF) >> 13);
        }
    }
}

/* Lee un bloque de 8x8 (código RLE terminado en FE00h) y le aplica la IDCT.
 * Devuelve 0 si ya no quedan datos. */
static int rl_block(int16_t *blk, const uint8_t *qt) {
    uint32_t n;
    memset(blk, 0, 64 * sizeof(int16_t));
    do {                                          /* FE00h al principio = relleno */
        if (hw_pos >= hw_total) return 0;
        n = hw_at(hw_pos++);
    } while (n == 0xFE00);
    int q = (n >> 10) & 0x3F, k = 0;
    int val = sext10(n) * qt[0];                  /* DC: sin la escala q */
    for (;;) {
        if (q == 0) val = sext10(n) * 2;          /* modo especial sin tabla ni zigzag */
        if (val < -0x400) val = -0x400;
        if (val > 0x3FF) val = 0x3FF;
        if (q > 0) blk[zagzig[k]] = (int16_t)val; else blk[k] = (int16_t)val;
        if (hw_pos >= hw_total) break;
        n = hw_at(hw_pos++);
        k += (int)((n >> 10) & 0x3F) + 1;         /* saltar ceros; FE00h termina el bloque */
        if (k > 63) break;
        val = (sext10(n) * qt[k] * q + 4) >> 3;
    }
    idct(blk);
    return 1;
}

static int decode_next(void) {
    static int16_t cr[64], cb[64], yb[64];
    int depth = (cmd >> 27) & 3;
    uint32_t sxor = (cmd & (1u << 26)) ? 0 : 0x80;   /* sin signo: sumar 128 */
    out_len = out_pos = 0;
    if (!decoding) return 0;

    if (depth < 2) {                                 /* gris: un bloque de 8x8 */
        cur_block = 4;
        if (!rl_block(yb, iq_y)) { decoding = 0; return 0; }
        uint8_t *o = (uint8_t *)out;
        if (depth == 1) {
            for (int i = 0; i < 64; i++) o[i] = (uint8_t)(yb[i] ^ sxor);
            out_len = 16;
        } else {
            for (int i = 0; i < 64; i += 2)
                o[i >> 1] = (uint8_t)((((yb[i] ^ sxor) >> 4) & 0xF) | (((yb[i + 1] ^ sxor) & 0xF0)));
            out_len = 8;
        }
        if (hw_pos >= hw_total) decoding = 0;
        return 1;
    }

    /* color: Cr, Cb y cuatro bloques de Y por macrobloque de 16x16 */
    cur_block = 4;
    if (!rl_block(cr, iq_uv)) { decoding = 0; return 0; }
    cur_block = 5;
    rl_block(cb, iq_uv);
    uint8_t *o8 = (uint8_t *)out;
    uint16_t *o16 = (uint16_t *)out;
    uint16_t bit15 = (cmd & (1u << 25)) ? 0x8000 : 0;
    for (int b = 0; b < 4; b++) {
        cur_block = b;
        rl_block(yb, iq_y);
        int xx = (b & 1) * 8, yy = (b >> 1) * 8;
        for (int y = 0; y < 8; y++)
            for (int x = 0; x < 8; x++) {
                int ci = ((x + xx) >> 1) + ((y + yy) >> 1) * 8;
                int R = cr[ci], B = cb[ci], Y = yb[y * 8 + x];
                int r = clamp_s8(Y + ((359 * R + 0x80) >> 8));
                int g = clamp_s8(Y + ((((-88 * B) & ~0x1F) + ((-183 * R) & ~0x07) + 0x80) >> 8));
                int bl = clamp_s8(Y + ((454 * B + 0x80) >> 8));
                r = (r ^ (int)sxor) & 0xFF; g = (g ^ (int)sxor) & 0xFF; bl = (bl ^ (int)sxor) & 0xFF;
                int p = (y + yy) * 16 + (x + xx);
                if (depth == 2) { o8[p * 3] = (uint8_t)r; o8[p * 3 + 1] = (uint8_t)g; o8[p * 3 + 2] = (uint8_t)bl; }
                else o16[p] = (uint16_t)((r >> 3) | ((g >> 3) << 5) | ((bl >> 3) << 10) | bit15);
            }
    }
    cur_block = 4;
    out_len = depth == 2 ? 192 : 128;
    if (hw_pos >= hw_total) decoding = 0;
    return 1;
}

/* ¿Quedan datos que no sean relleno? */
static int more_input(void) {
    for (uint32_t i = hw_pos; i < hw_total; i++) if (hw_at(i) != 0xFE00) return 1;
    return 0;
}

static void params_done(void) {
    switch (cmd >> 29) {
    case 1:                                          /* decodificar macrobloques */
        hw_pos = 0; hw_total = n_param * 2;
        decoding = hw_total > 0;
        break;
    case 2: {                                        /* tablas de cuantización */
        const uint8_t *b = (const uint8_t *)param;
        memcpy(iq_y, b, 64);
        if (cmd & 1) memcpy(iq_uv, b + 64, 64);
        break;
    }
    case 3:                                          /* tabla de escala de la IDCT */
        for (int i = 0; i < 64; i++) idct_k[i] = (int16_t)hw_at((uint32_t)i) >> 3;
        break;
    }
}

void mdec_write_cmd(uint32_t v) {
    if (n_param < n_need) {
        param[n_param++] = v;
        if (n_param == n_need) params_done();
        return;
    }
    cmd = v; n_param = 0;
    decoding = 0; hw_pos = hw_total = 0; out_len = out_pos = 0;
    switch (v >> 29) {
    case 1: n_need = v & 0xFFFF; break;
    case 2: n_need = (v & 1) ? 32 : 16; break;
    case 3: n_need = 32; break;
    default: n_need = 0; break;
    }
    if (n_need == 0) params_done();
}

void mdec_write_ctrl(uint32_t v) {
    if (v & 0x80000000u) {                           /* reset: cancela el comando */
        cmd = 0; n_param = n_need = 0; hw_pos = hw_total = 0;
        decoding = 0; out_len = out_pos = 0; cur_block = 4;
    }
    ctrl = v & 0x60000000u;
}

uint32_t mdec_read_data(void) {
    if (out_pos >= out_len) decode_next();
    return out_pos < out_len ? out[out_pos++] : 0;
}

/* Hay datos para DMA1: el comando de decodificar tiene todos sus parámetros */
int mdec_out_ready(void) {
    return out_pos < out_len || decoding;
}

uint32_t mdec_status(void) {
    uint32_t s = 0;
    int have_out = out_pos < out_len || (decoding && more_input());
    if (!have_out) s |= 1u << 31;                                    /* FIFO de salida vacío */
    if (n_param < n_need || (decoding && more_input())) s |= 1u << 29;   /* ocupado */
    if ((ctrl & (1u << 30)) && n_param < n_need) s |= 1u << 28;      /* pide datos (DMA0) */
    if ((ctrl & (1u << 29)) && have_out) s |= 1u << 27;              /* tiene datos (DMA1) */
    s |= ((cmd >> 25) & 0xF) << 23;
    s |= (uint32_t)(cur_block & 7) << 16;
    s |= (n_need - n_param - 1) & 0xFFFF;
    return s;
}
