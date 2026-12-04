/* GTE (Geometry Transformation Engine, COP2): matemática 3D en punto fijo.
 * Implementado según la documentación psx-spx, incluida la división UNR
 * del hardware y las saturaciones/flags. */
#include "psxrt.h"

typedef struct { int16_t x, y, z; } v16;

static struct {
    v16 v[3];
    uint8_t rgbc[4];
    uint16_t otz;
    int16_t ir[4];
    int16_t sx[3], sy[3];
    uint16_t sz[4];
    uint8_t rgb[3][4];
    uint32_t res1;
    int32_t mac[4];
    uint32_t lzcs, lzcr;
    int16_t rt[3][3], llm[3][3], lcm[3][3];
    int32_t tr[3], bk[3], fc[3];
    int32_t ofx, ofy;
    uint16_t h;
    int16_t dqa;
    int32_t dqb;
    int16_t zsf3, zsf4;
    uint32_t flag;
} g;

static const uint8_t unr_table[257] = {
    0xFF,0xFD,0xFB,0xF9,0xF7,0xF5,0xF3,0xF1,0xEF,0xEE,0xEC,0xEA,0xE8,0xE6,0xE4,0xE3,
    0xE1,0xDF,0xDD,0xDC,0xDA,0xD8,0xD6,0xD5,0xD3,0xD1,0xD0,0xCE,0xCD,0xCB,0xC9,0xC8,
    0xC6,0xC5,0xC3,0xC1,0xC0,0xBE,0xBD,0xBB,0xBA,0xB8,0xB7,0xB5,0xB4,0xB2,0xB1,0xB0,
    0xAE,0xAD,0xAB,0xAA,0xA9,0xA7,0xA6,0xA4,0xA3,0xA2,0xA0,0x9F,0x9E,0x9C,0x9B,0x9A,
    0x99,0x97,0x96,0x95,0x94,0x92,0x91,0x90,0x8F,0x8D,0x8C,0x8B,0x8A,0x89,0x87,0x86,
    0x85,0x84,0x83,0x82,0x81,0x7F,0x7E,0x7D,0x7C,0x7B,0x7A,0x79,0x78,0x77,0x75,0x74,
    0x73,0x72,0x71,0x70,0x6F,0x6E,0x6D,0x6C,0x6B,0x6A,0x69,0x68,0x67,0x66,0x65,0x64,
    0x63,0x62,0x61,0x60,0x5F,0x5E,0x5D,0x5D,0x5C,0x5B,0x5A,0x59,0x58,0x57,0x56,0x55,
    0x54,0x53,0x53,0x52,0x51,0x50,0x4F,0x4E,0x4D,0x4D,0x4C,0x4B,0x4A,0x49,0x48,0x48,
    0x47,0x46,0x45,0x44,0x43,0x43,0x42,0x41,0x40,0x3F,0x3F,0x3E,0x3D,0x3C,0x3C,0x3B,
    0x3A,0x39,0x39,0x38,0x37,0x36,0x36,0x35,0x34,0x33,0x33,0x32,0x31,0x31,0x30,0x2F,
    0x2E,0x2E,0x2D,0x2C,0x2C,0x2B,0x2A,0x2A,0x29,0x28,0x28,0x27,0x26,0x26,0x25,0x24,
    0x24,0x23,0x22,0x22,0x21,0x20,0x20,0x1F,0x1E,0x1E,0x1D,0x1D,0x1C,0x1B,0x1B,0x1A,
    0x19,0x19,0x18,0x18,0x17,0x16,0x16,0x15,0x15,0x14,0x14,0x13,0x12,0x12,0x11,0x11,
    0x10,0x0F,0x0F,0x0E,0x0E,0x0D,0x0D,0x0C,0x0C,0x0B,0x0A,0x0A,0x09,0x09,0x08,0x08,
    0x07,0x07,0x06,0x06,0x05,0x05,0x04,0x04,0x03,0x03,0x02,0x02,0x01,0x01,0x00,0x00,
    0x00
};

/* ------------------------------------------------------- saturaciones */
static int64_t mac_check(int n, int64_t v) {
    /* MAC1..3: 44 bits con signo */
    if (v > 0x7FFFFFFFFFFLL) g.flag |= (1u << (31 - n));
    else if (v < -0x80000000000LL) g.flag |= (1u << (28 - n));
    /* extender signo a 44 bits */
    return (v << 20) >> 20;
}
static int64_t mac0_check(int64_t v) {
    if (v > 0x7FFFFFFFLL) g.flag |= 1u << 16;
    else if (v < -0x80000000LL) g.flag |= 1u << 15;
    return v;
}
static int16_t ir_sat(int n, int32_t v, int lm) {
    int32_t lo = lm ? 0 : -0x8000;
    if (v < lo) { g.flag |= 1u << (25 - n); return (int16_t)lo; }
    if (v > 0x7FFF) { g.flag |= 1u << (25 - n); return 0x7FFF; }
    return (int16_t)v;
}
static void set_mac_ir(int n, int64_t v, int sf, int lm) {
    v = mac_check(n, v);
    g.mac[n] = (int32_t)(v >> (sf * 12));
    g.ir[n] = ir_sat(n, g.mac[n], lm);
}
static uint8_t col_sat(int n, int32_t v) {
    if (v < 0) { g.flag |= 1u << (22 - n); return 0; }
    if (v > 0xFF) { g.flag |= 1u << (22 - n); return 0xFF; }
    return (uint8_t)v;
}
static void push_color(void) {
    g.rgb[0][0] = g.rgb[1][0]; g.rgb[0][1] = g.rgb[1][1]; g.rgb[0][2] = g.rgb[1][2]; g.rgb[0][3] = g.rgb[1][3];
    g.rgb[1][0] = g.rgb[2][0]; g.rgb[1][1] = g.rgb[2][1]; g.rgb[1][2] = g.rgb[2][2]; g.rgb[1][3] = g.rgb[2][3];
    g.rgb[2][0] = col_sat(1, g.mac[1] >> 4);
    g.rgb[2][1] = col_sat(2, g.mac[2] >> 4);
    g.rgb[2][2] = col_sat(3, g.mac[3] >> 4);
    g.rgb[2][3] = g.rgbc[3];
}
static void push_sz(int64_t v) {
    g.sz[0] = g.sz[1]; g.sz[1] = g.sz[2]; g.sz[2] = g.sz[3];
    if (v < 0) { g.flag |= 1u << 18; v = 0; }
    else if (v > 0xFFFF) { g.flag |= 1u << 18; v = 0xFFFF; }
    g.sz[3] = (uint16_t)v;
}
static void push_sxy(int64_t x, int64_t y) {
    g.sx[0] = g.sx[1]; g.sy[0] = g.sy[1];
    g.sx[1] = g.sx[2]; g.sy[1] = g.sy[2];
    if (x < -0x400) { g.flag |= 1u << 14; x = -0x400; } else if (x > 0x3FF) { g.flag |= 1u << 14; x = 0x3FF; }
    if (y < -0x400) { g.flag |= 1u << 13; y = -0x400; } else if (y > 0x3FF) { g.flag |= 1u << 13; y = 0x3FF; }
    g.sx[2] = (int16_t)x; g.sy[2] = (int16_t)y;
}

static int clz16(uint16_t v) { int n = 0; if (!v) return 16; while (!(v & 0x8000)) { v <<= 1; n++; } return n; }

static uint32_t gte_divide(uint16_t h, uint16_t sz3) {
    if (h < sz3 * 2) {
        int z = clz16(sz3);
        uint32_t n = (uint32_t)h << z;
        uint32_t d = (uint32_t)sz3 << z;
        uint32_t u = unr_table[(d - 0x7FC0) >> 7] + 0x101;
        d = (0x2000080 - (d * u)) >> 8;
        d = (0x0000080 + (d * u)) >> 8;
        uint64_t r = (((uint64_t)n * d) + 0x8000) >> 16;
        return r > 0x1FFFF ? 0x1FFFF : (uint32_t)r;
    }
    g.flag |= 1u << 17;
    return 0x1FFFF;
}

/* -------------------------------------------------------- operaciones */
static void rtp(int idx, int sf, int lm, int last) {
    v16 *v = &g.v[idx];
    int64_t m1 = mac_check(1, mac_check(1, mac_check(1, (int64_t)g.tr[0] * 0x1000 + g.rt[0][0] * v->x) + g.rt[0][1] * v->y) + g.rt[0][2] * v->z);
    int64_t m2 = mac_check(2, mac_check(2, mac_check(2, (int64_t)g.tr[1] * 0x1000 + g.rt[1][0] * v->x) + g.rt[1][1] * v->y) + g.rt[1][2] * v->z);
    int64_t m3 = mac_check(3, mac_check(3, mac_check(3, (int64_t)g.tr[2] * 0x1000 + g.rt[2][0] * v->x) + g.rt[2][1] * v->y) + g.rt[2][2] * v->z);
    g.mac[1] = (int32_t)(m1 >> (sf * 12));
    g.mac[2] = (int32_t)(m2 >> (sf * 12));
    g.mac[3] = (int32_t)(m3 >> (sf * 12));
    g.ir[1] = ir_sat(1, g.mac[1], lm);
    g.ir[2] = ir_sat(2, g.mac[2], lm);
    /* IR3: el flag se evalúa como si lm=0 sobre (MAC3 >> 12) */
    {
        int32_t z12 = (int32_t)(m3 >> 12);
        if (z12 < -0x8000 || z12 > 0x7FFF) g.flag |= 1u << 22;
        int32_t lo = lm ? 0 : -0x8000;
        int32_t v3 = g.mac[3];
        g.ir[3] = (int16_t)(v3 < lo ? lo : (v3 > 0x7FFF ? 0x7FFF : v3));
    }
    push_sz(m3 >> 12);
    uint32_t q = gte_divide(g.h, g.sz[3]);
    int64_t x = mac0_check((int64_t)q * g.ir[1] + g.ofx);
    int64_t y = mac0_check((int64_t)q * g.ir[2] + g.ofy);
    push_sxy(x >> 16, y >> 16);
    if (last) {
        int64_t d = mac0_check((int64_t)q * g.dqa + g.dqb);
        g.mac[0] = (int32_t)d;
        int64_t ir0 = d >> 12;
        if (ir0 < 0) { g.flag |= 1u << 12; ir0 = 0; } else if (ir0 > 0x1000) { g.flag |= 1u << 12; ir0 = 0x1000; }
        g.ir[0] = (int16_t)ir0;
    }
}

static void mat_vec(int16_t m[3][3], int32_t vx, int32_t vy, int32_t vz, const int32_t *t, int sf, int lm) {
    for (int n = 0; n < 3; n++) {
        int64_t acc = t ? (int64_t)t[n] * 0x1000 : 0;
        acc = mac_check(n + 1, acc + (int64_t)m[n][0] * vx);
        acc = mac_check(n + 1, acc + (int64_t)m[n][1] * vy);
        acc = mac_check(n + 1, acc + (int64_t)m[n][2] * vz);
        g.mac[n + 1] = (int32_t)(acc >> (sf * 12));
        g.ir[n + 1] = ir_sat(n + 1, g.mac[n + 1], lm);
    }
}

/* MAC = MAC + (FC - MAC) * IR0 */
static void interp_fc(int64_t m1, int64_t m2, int64_t m3, int sf, int lm) {
    int64_t m[3] = { m1, m2, m3 };
    for (int n = 0; n < 3; n++) {
        int64_t d = mac_check(n + 1, ((int64_t)g.fc[n] << 12) - m[n]);
        int32_t t = (int32_t)(d >> (sf * 12));
        int16_t irv = ir_sat(n + 1, t, 0);
        int64_t r = mac_check(n + 1, (int64_t)irv * g.ir[0] + m[n]);
        g.mac[n + 1] = (int32_t)(r >> (sf * 12));
    }
    for (int n = 1; n <= 3; n++) g.ir[n] = ir_sat(n, g.mac[n], lm);
}

static void ncx(int idx, int sf, int lm, int mode) { /* mode 0=NC, 1=NCC, 2=NCD */
    v16 *v = &g.v[idx];
    mat_vec(g.llm, v->x, v->y, v->z, NULL, sf, lm);
    mat_vec(g.lcm, g.ir[1], g.ir[2], g.ir[3], g.bk, sf, lm);
    if (mode >= 1) {
        int64_t m1 = ((int64_t)g.rgbc[0] * g.ir[1]) << 4;
        int64_t m2 = ((int64_t)g.rgbc[1] * g.ir[2]) << 4;
        int64_t m3 = ((int64_t)g.rgbc[2] * g.ir[3]) << 4;
        if (mode == 2) interp_fc(m1, m2, m3, sf, lm);
        else {
            g.mac[1] = (int32_t)(mac_check(1, m1) >> (sf * 12));
            g.mac[2] = (int32_t)(mac_check(2, m2) >> (sf * 12));
            g.mac[3] = (int32_t)(mac_check(3, m3) >> (sf * 12));
            for (int n = 1; n <= 3; n++) g.ir[n] = ir_sat(n, g.mac[n], lm);
        }
    }
    push_color();
}

void gte_command(uint32_t cmd) {
    int sf = (cmd >> 19) & 1, lm = (cmd >> 10) & 1;
    int op = cmd & 0x3F;
    g.flag = 0;
    switch (op) {
    case 0x01: rtp(0, sf, lm, 1); break;                                   /* RTPS */
    case 0x30: rtp(0, sf, lm, 0); rtp(1, sf, lm, 0); rtp(2, sf, lm, 1); break; /* RTPT */
    case 0x06: {                                                           /* NCLIP */
        int64_t v = (int64_t)g.sx[0] * g.sy[1] + (int64_t)g.sx[1] * g.sy[2] + (int64_t)g.sx[2] * g.sy[0]
                  - (int64_t)g.sx[0] * g.sy[2] - (int64_t)g.sx[1] * g.sy[0] - (int64_t)g.sx[2] * g.sy[1];
        g.mac[0] = (int32_t)mac0_check(v);
        break;
    }
    case 0x2D: case 0x2E: {                                                /* AVSZ3 / AVSZ4 */
        int64_t v = (op == 0x2D) ? (int64_t)g.zsf3 * (g.sz[1] + g.sz[2] + g.sz[3])
                                 : (int64_t)g.zsf4 * (g.sz[0] + g.sz[1] + g.sz[2] + g.sz[3]);
        g.mac[0] = (int32_t)mac0_check(v);
        int64_t o = v >> 12;
        if (o < 0) { g.flag |= 1u << 18; o = 0; } else if (o > 0xFFFF) { g.flag |= 1u << 18; o = 0xFFFF; }
        g.otz = (uint16_t)o;
        break;
    }
    case 0x12: {                                                           /* MVMVA */
        int mx = (cmd >> 17) & 3, vv = (cmd >> 15) & 3, cv = (cmd >> 13) & 3;
        int16_t (*m)[3] = mx == 0 ? g.rt : mx == 1 ? g.llm : g.lcm;
        int16_t garbage[3][3];
        if (mx == 3) {
            int16_t r = (int16_t)(g.rgbc[0] << 4);
            garbage[0][0] = -r; garbage[0][1] = r; garbage[0][2] = g.ir[0];
            garbage[1][0] = garbage[1][1] = garbage[1][2] = g.rt[0][2];
            garbage[2][0] = garbage[2][1] = garbage[2][2] = g.rt[1][1];
            m = garbage;
        }
        int32_t x, y, z;
        if (vv == 3) { x = g.ir[1]; y = g.ir[2]; z = g.ir[3]; }
        else { x = g.v[vv].x; y = g.v[vv].y; z = g.v[vv].z; }
        const int32_t *t = cv == 0 ? g.tr : cv == 1 ? g.bk : cv == 2 ? g.fc : NULL;
        if (cv == 2) {
            /* error de hardware: FC no se suma bien; solo quedan los dos últimos productos */
            for (int n = 0; n < 3; n++) {
                int64_t acc = mac_check(n + 1, (int64_t)m[n][1] * y);
                acc = mac_check(n + 1, acc + (int64_t)m[n][2] * z);
                g.mac[n + 1] = (int32_t)(acc >> (sf * 12));
                g.ir[n + 1] = ir_sat(n + 1, g.mac[n + 1], lm);
            }
        } else mat_vec(m, x, y, z, t, sf, lm);
        break;
    }
    case 0x28: {                                                           /* SQR */
        for (int n = 1; n <= 3; n++) {
            int64_t v = (int64_t)g.ir[n] * g.ir[n];
            g.mac[n] = (int32_t)(mac_check(n, v) >> (sf * 12));
            g.ir[n] = ir_sat(n, g.mac[n], lm);
        }
        break;
    }
    case 0x0C: {                                                           /* OP */
        int32_t d1 = g.rt[0][0], d2 = g.rt[1][1], d3 = g.rt[2][2];
        int64_t a = (int64_t)g.ir[3] * d2 - (int64_t)g.ir[2] * d3;
        int64_t b = (int64_t)g.ir[1] * d3 - (int64_t)g.ir[3] * d1;
        int64_t c = (int64_t)g.ir[2] * d1 - (int64_t)g.ir[1] * d2;
        set_mac_ir(1, a, sf, lm); set_mac_ir(2, b, sf, lm); set_mac_ir(3, c, sf, lm);
        break;
    }
    case 0x1E: ncx(0, sf, lm, 0); break;                                    /* NCS */
    case 0x20: ncx(0, sf, lm, 0); ncx(1, sf, lm, 0); ncx(2, sf, lm, 0); break; /* NCT */
    case 0x1B: ncx(0, sf, lm, 1); break;                                    /* NCCS */
    case 0x3F: ncx(0, sf, lm, 1); ncx(1, sf, lm, 1); ncx(2, sf, lm, 1); break; /* NCCT */
    case 0x13: ncx(0, sf, lm, 2); break;                                    /* NCDS */
    case 0x16: ncx(0, sf, lm, 2); ncx(1, sf, lm, 2); ncx(2, sf, lm, 2); break; /* NCDT */
    case 0x1C: case 0x14: {                                                /* CC / CDP */
        mat_vec(g.lcm, g.ir[1], g.ir[2], g.ir[3], g.bk, sf, lm);
        int64_t m1 = ((int64_t)g.rgbc[0] * g.ir[1]) << 4;
        int64_t m2 = ((int64_t)g.rgbc[1] * g.ir[2]) << 4;
        int64_t m3 = ((int64_t)g.rgbc[2] * g.ir[3]) << 4;
        if (op == 0x14) interp_fc(m1, m2, m3, sf, lm);
        else {
            g.mac[1] = (int32_t)(mac_check(1, m1) >> (sf * 12));
            g.mac[2] = (int32_t)(mac_check(2, m2) >> (sf * 12));
            g.mac[3] = (int32_t)(mac_check(3, m3) >> (sf * 12));
            for (int n = 1; n <= 3; n++) g.ir[n] = ir_sat(n, g.mac[n], lm);
        }
        push_color();
        break;
    }
    case 0x29: {                                                           /* DCPL */
        int64_t m1 = ((int64_t)g.rgbc[0] * g.ir[1]) << 4;
        int64_t m2 = ((int64_t)g.rgbc[1] * g.ir[2]) << 4;
        int64_t m3 = ((int64_t)g.rgbc[2] * g.ir[3]) << 4;
        interp_fc(m1, m2, m3, sf, lm);
        push_color();
        break;
    }
    case 0x10: case 0x2A: {                                                /* DPCS / DPCT */
        int times = (op == 0x2A) ? 3 : 1;
        for (int k = 0; k < times; k++) {
            uint8_t *c = (op == 0x2A) ? g.rgb[0] : g.rgbc;
            interp_fc((int64_t)c[0] << 16, (int64_t)c[1] << 16, (int64_t)c[2] << 16, sf, lm);
            push_color();
        }
        break;
    }
    case 0x11:                                                             /* INTPL */
        interp_fc((int64_t)g.ir[1] << 12, (int64_t)g.ir[2] << 12, (int64_t)g.ir[3] << 12, sf, lm);
        push_color();
        break;
    case 0x3D: case 0x3E: {                                                /* GPF / GPL */
        for (int n = 1; n <= 3; n++) {
            int64_t base = (op == 0x3E) ? ((int64_t)g.mac[n] << (sf * 12)) : 0;
            int64_t v = mac_check(n, (int64_t)g.ir[n] * g.ir[0] + base);
            g.mac[n] = (int32_t)(v >> (sf * 12));
        }
        for (int n = 1; n <= 3; n++) g.ir[n] = ir_sat(n, g.mac[n], lm);
        push_color();
        break;
    }
    default: break;
    }
    if (g.flag & 0x7F87E000u) g.flag |= 0x80000000u;
}

/* ----------------------------------------------------------- registros */
static uint32_t pack16(int16_t a, int16_t b) { return (uint16_t)a | ((uint32_t)(uint16_t)b << 16); }
static int sat5(int16_t v) { int x = v >> 7; return x < 0 ? 0 : (x > 0x1F ? 0x1F : x); }

uint32_t gte_read_data(int r) {
    switch (r) {
    case 0: return pack16(g.v[0].x, g.v[0].y);
    case 1: return (uint32_t)(int32_t)g.v[0].z;
    case 2: return pack16(g.v[1].x, g.v[1].y);
    case 3: return (uint32_t)(int32_t)g.v[1].z;
    case 4: return pack16(g.v[2].x, g.v[2].y);
    case 5: return (uint32_t)(int32_t)g.v[2].z;
    case 6: return g.rgbc[0] | (g.rgbc[1] << 8) | (g.rgbc[2] << 16) | ((uint32_t)g.rgbc[3] << 24);
    case 7: return g.otz;
    case 8: case 9: case 10: case 11: return (uint32_t)(int32_t)g.ir[r - 8];
    case 12: case 13: case 14: return pack16(g.sx[r - 12], g.sy[r - 12]);
    case 15: return pack16(g.sx[2], g.sy[2]);
    case 16: case 17: case 18: case 19: return g.sz[r - 16];
    case 20: case 21: case 22: { uint8_t *c = g.rgb[r - 20]; return c[0] | (c[1] << 8) | (c[2] << 16) | ((uint32_t)c[3] << 24); }
    case 23: return g.res1;
    case 24: case 25: case 26: case 27: return (uint32_t)g.mac[r - 24];
    case 28: case 29: return sat5(g.ir[1]) | (sat5(g.ir[2]) << 5) | (sat5(g.ir[3]) << 10);
    case 30: return g.lzcs;
    case 31: return g.lzcr;
    }
    return 0;
}

void gte_write_data(int r, uint32_t v) {
    switch (r) {
    case 0: g.v[0].x = (int16_t)v; g.v[0].y = (int16_t)(v >> 16); break;
    case 1: g.v[0].z = (int16_t)v; break;
    case 2: g.v[1].x = (int16_t)v; g.v[1].y = (int16_t)(v >> 16); break;
    case 3: g.v[1].z = (int16_t)v; break;
    case 4: g.v[2].x = (int16_t)v; g.v[2].y = (int16_t)(v >> 16); break;
    case 5: g.v[2].z = (int16_t)v; break;
    case 6: g.rgbc[0] = v; g.rgbc[1] = v >> 8; g.rgbc[2] = v >> 16; g.rgbc[3] = v >> 24; break;
    case 7: g.otz = (uint16_t)v; break;
    case 8: case 9: case 10: case 11: g.ir[r - 8] = (int16_t)v; break;
    case 12: case 13: case 14: g.sx[r - 12] = (int16_t)v; g.sy[r - 12] = (int16_t)(v >> 16); break;
    case 15:
        g.sx[0] = g.sx[1]; g.sy[0] = g.sy[1]; g.sx[1] = g.sx[2]; g.sy[1] = g.sy[2];
        g.sx[2] = (int16_t)v; g.sy[2] = (int16_t)(v >> 16); break;
    case 16: case 17: case 18: case 19: g.sz[r - 16] = (uint16_t)v; break;
    case 20: case 21: case 22: { uint8_t *c = g.rgb[r - 20]; c[0] = v; c[1] = v >> 8; c[2] = v >> 16; c[3] = v >> 24; break; }
    case 23: g.res1 = v; break;
    case 24: case 25: case 26: case 27: g.mac[r - 24] = (int32_t)v; break;
    case 28:
        g.ir[1] = (int16_t)((v & 0x1F) << 7);
        g.ir[2] = (int16_t)(((v >> 5) & 0x1F) << 7);
        g.ir[3] = (int16_t)(((v >> 10) & 0x1F) << 7);
        break;
    case 29: break;
    case 30: {
        g.lzcs = v;
        uint32_t x = (v & 0x80000000u) ? ~v : v;
        int n = 0;
        while (n < 32 && !(x & 0x80000000u)) { x <<= 1; n++; }
        g.lzcr = n;
        break;
    }
    case 31: break;
    }
}

static uint32_t mat_read(int16_t m[3][3], int i) {
    int16_t *f = &m[0][0];
    if (i == 4) return (uint32_t)(int32_t)f[8];
    return pack16(f[i * 2], f[i * 2 + 1]);
}
static void mat_write(int16_t m[3][3], int i, uint32_t v) {
    int16_t *f = &m[0][0];
    if (i == 4) { f[8] = (int16_t)v; return; }
    f[i * 2] = (int16_t)v; f[i * 2 + 1] = (int16_t)(v >> 16);
}

uint32_t gte_read_ctrl(int r) {
    if (r <= 4) return mat_read(g.rt, r);
    if (r <= 7) return (uint32_t)g.tr[r - 5];
    if (r <= 12) return mat_read(g.llm, r - 8);
    if (r <= 15) return (uint32_t)g.bk[r - 13];
    if (r <= 20) return mat_read(g.lcm, r - 16);
    if (r <= 23) return (uint32_t)g.fc[r - 21];
    switch (r) {
    case 24: return (uint32_t)g.ofx;
    case 25: return (uint32_t)g.ofy;
    case 26: return (uint32_t)(int32_t)(int16_t)g.h;   /* error de hardware: extiende signo */
    case 27: return (uint32_t)(int32_t)g.dqa;
    case 28: return (uint32_t)g.dqb;
    case 29: return (uint32_t)(int32_t)g.zsf3;
    case 30: return (uint32_t)(int32_t)g.zsf4;
    case 31: return g.flag;
    }
    return 0;
}

void gte_write_ctrl(int r, uint32_t v) {
    if (r <= 4) { mat_write(g.rt, r, v); return; }
    if (r <= 7) { g.tr[r - 5] = (int32_t)v; return; }
    if (r <= 12) { mat_write(g.llm, r - 8, v); return; }
    if (r <= 15) { g.bk[r - 13] = (int32_t)v; return; }
    if (r <= 20) { mat_write(g.lcm, r - 16, v); return; }
    if (r <= 23) { g.fc[r - 21] = (int32_t)v; return; }
    switch (r) {
    case 24: g.ofx = (int32_t)v; break;
    case 25: g.ofy = (int32_t)v; break;
    case 26: g.h = (uint16_t)v; break;
    case 27: g.dqa = (int16_t)v; break;
    case 28: g.dqb = (int32_t)v; break;
    case 29: g.zsf3 = (int16_t)v; break;
    case 30: g.zsf4 = (int16_t)v; break;
    case 31: g.flag = (v & 0x7FFFF000u); if (g.flag & 0x7F87E000u) g.flag |= 0x80000000u; break;
    }
}
