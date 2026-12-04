/* Configuración por juego: mapeo de controles (controles.ini) y memory cards
 * guardadas en el disco (memcard1.mcd / memcard2.mcd, formato estándar .mcd
 * de 128 KB compatible con emuladores de PC). */
#include "psxrt.h"
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>

/* estado de las memory cards (definido más abajo) */
static int card_loaded[2], card_dirty[2], card_idle[2];
static void card_save(int s);

/* ------------------------------------------------------------ controles */
static const char *xb_names[XB_COUNT] = {
    "A", "B", "X", "Y", "NEGRO", "BLANCO", "LT", "RT", "START", "BACK",
    "STICK_IZQ_CLICK", "STICK_DER_CLICK", "DPAD_ARRIBA", "DPAD_ABAJO", "DPAD_IZQUIERDA", "DPAD_DERECHA",
    "STICK_IZQ_ARRIBA", "STICK_IZQ_ABAJO", "STICK_IZQ_IZQUIERDA", "STICK_IZQ_DERECHA",
    "STICK_DER_ARRIBA", "STICK_DER_ABAJO", "STICK_DER_IZQUIERDA", "STICK_DER_DERECHA",
};
static const struct { const char *name; uint16_t bit; } ps_buttons[16] = {
    { "select", PAD_SELECT }, { "l3", PAD_L3 }, { "r3", PAD_R3 }, { "start", PAD_START },
    { "arriba", PAD_UP }, { "derecha", PAD_RIGHT }, { "abajo", PAD_DOWN }, { "izquierda", PAD_LEFT },
    { "l2", PAD_L2 }, { "r2", PAD_R2 }, { "l1", PAD_L1 }, { "r1", PAD_R1 },
    { "triangulo", PAD_TRI }, { "circulo", PAD_CIRCLE }, { "cruz", PAD_CROSS }, { "cuadrado", PAD_SQUARE },
};
/* para cada botón de PS1: máscara de botones del Xbox que lo activan */
static uint32_t map_mask[16];
static int stick_as_dpad = 1;
static uint32_t exit_combo;
static char card_file[2][64] = { "memcard1.mcd", "memcard2.mcd" };

static void default_map(void) {
    static const int def[16][2] = {
        { XB_BACK, -1 }, { XB_LTHUMB, -1 }, { XB_RTHUMB, -1 }, { XB_START, -1 },
        { XB_DUP, -1 }, { XB_DRIGHT, -1 }, { XB_DDOWN, -1 }, { XB_DLEFT, -1 },
        { XB_LT, -1 }, { XB_RT, -1 }, { XB_WHITE, -1 }, { XB_BLACK, -1 },
        { XB_Y, -1 }, { XB_B, -1 }, { XB_A, -1 }, { XB_X, -1 },
    };
    for (int i = 0; i < 16; i++) map_mask[i] = 1u << def[i][0];
    exit_combo = (1u << XB_BACK) | (1u << XB_START) | (1u << XB_LT) | (1u << XB_RT);
}

static int xb_index(const char *name) {
    for (int i = 0; i < XB_COUNT; i++) {
        const char *a = xb_names[i], *b = name;
        while (*a && *b && toupper((unsigned char)*a) == toupper((unsigned char)*b)) { a++; b++; }
        if (!*a && !*b) return i;
    }
    return -1;
}

static char *trim(char *s) {
    while (isspace((unsigned char)*s)) s++;
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) *--e = 0;
    return s;
}

/* Lista "A+B" o "A,B" -> máscara de botones del Xbox */
static uint32_t parse_buttons(char *v) {
    uint32_t m = 0;
    char *tok = v;
    while (tok && *tok) {
        char *sep = strpbrk(tok, ",+|");
        if (sep) *sep = 0;
        int idx = xb_index(trim(tok));
        if (idx >= 0) m |= 1u << idx;
        tok = sep ? sep + 1 : NULL;
    }
    return m;
}

void psx_config_load(void) {
    default_map();
    char path[260];
    FILE *f = fopen(plat_data_path("controles.ini", path, sizeof(path)), "r");
    if (!f) { psx_log("[config] controles.ini no encontrado: se usan los controles por defecto\n"); return; }
    char line[256], section[32] = "";
    while (fgets(line, sizeof(line), f)) {
        char *s = trim(line);
        if (!*s || *s == ';' || *s == '#') continue;
        if (*s == '[') { char *e = strchr(s, ']'); if (e) *e = 0; snprintf(section, sizeof(section), "%s", s + 1); continue; }
        char *eq = strchr(s, '=');
        if (!eq) continue;
        *eq = 0;
        char *key = trim(s), *val = trim(eq + 1);
        for (char *p = key; *p; p++) *p = (char)tolower((unsigned char)*p);
        if (!strcmp(section, "mando")) {
            if (!strcmp(key, "stick_izquierdo_como_dpad")) { stick_as_dpad = (*val == 's' || *val == 'S' || *val == '1'); continue; }
            if (!strcmp(key, "salir")) { exit_combo = parse_buttons(val); continue; }
            for (int i = 0; i < 16; i++)
                if (!strcmp(key, ps_buttons[i].name)) { map_mask[i] = parse_buttons(val); break; }
        } else if (!strcmp(section, "memcard")) {
            if (!strcmp(key, "slot1")) snprintf(card_file[0], sizeof(card_file[0]), "%s", val);
            if (!strcmp(key, "slot2")) snprintf(card_file[1], sizeof(card_file[1]), "%s", val);
        }
    }
    fclose(f);
    psx_log("[config] controles.ini cargado\n");
    psx_pad_update();
}

void psx_pad_update(void) {
    uint32_t raw = plat_input.raw;
    if (stick_as_dpad) {
        if (raw & (1u << XB_LS_UP)) raw |= 1u << XB_DUP;
        if (raw & (1u << XB_LS_DOWN)) raw |= 1u << XB_DDOWN;
        if (raw & (1u << XB_LS_LEFT)) raw |= 1u << XB_DLEFT;
        if (raw & (1u << XB_LS_RIGHT)) raw |= 1u << XB_DRIGHT;
    }
    uint16_t b = 0;
    for (int i = 0; i < 16; i++) if (raw & map_mask[i]) b |= ps_buttons[i].bit;
    plat_input.buttons = b;
    /* guardar la memory card unos 0,5 s después de la última escritura */
    for (int s = 0; s < 2; s++)
        if (card_loaded[s] && card_dirty[s] && ++card_idle[s] > 30) card_save(s);
    if (exit_combo && (plat_input.raw & exit_combo) == exit_combo) plat_input.quit = 1;
}

/* ---------------------------------------------------------- memory card */
#define CARD_SIZE 0x20000
static uint8_t card[2][CARD_SIZE];
static uint8_t card_flag[2] = { 0x08, 0x08 };
static struct { int step; uint8_t cmd; uint16_t sector; uint8_t chk; int i; } mc[2];

static void card_format(uint8_t *c) {
    memset(c, 0, CARD_SIZE);
    for (int fr = 0; fr < 64; fr++) {
        uint8_t *f = c + fr * 128;
        if (fr == 0 || fr == 63) { f[0] = 'M'; f[1] = 'C'; }
        else if (fr < 16) { f[0] = 0xA0; f[8] = 0xFF; f[9] = 0xFF; }
        else if (fr < 36) { f[0] = f[1] = f[2] = f[3] = 0xFF; f[8] = 0xFF; f[9] = 0xFF; }
        uint8_t x = 0;
        for (int k = 0; k < 127; k++) x ^= f[k];
        f[127] = x;
    }
}

static void card_load(int s) {
    if (card_loaded[s]) return;
    card_loaded[s] = 1;
    char path[260];
    FILE *f = fopen(plat_data_path(card_file[s], path, sizeof(path)), "rb");
    if (f) {
        size_t n = fread(card[s], 1, CARD_SIZE, f);
        fclose(f);
        if (n == CARD_SIZE) { psx_log("[memcard] slot %d: %s cargada\n", s + 1, card_file[s]); return; }
    }
    card_format(card[s]);
    card_dirty[s] = 1;   /* crear el archivo formateado en el primer guardado */
    psx_log("[memcard] slot %d: tarjeta nueva formateada (%s)\n", s + 1, card_file[s]);
}

static void card_save(int s) {
    char path[260];
    FILE *f = fopen(plat_data_path(card_file[s], path, sizeof(path)), "wb");
    if (!f) { psx_log("[memcard] no se pudo guardar %s\n", card_file[s]); return; }
    fwrite(card[s], 1, CARD_SIZE, f);
    fclose(f);
    card_dirty[s] = 0;
}

/* Lee o escribe un sector de 128 bytes directamente (lo usa la BIOS HLE) */
int memcard_sector(int s, uint32_t sector, uint8_t *buf, int write) {
    if (s < 0 || s > 1 || sector >= CARD_SIZE / 128) return 0;
    card_load(s);
    uint8_t *p = card[s] + sector * 128;
    if (write) {
        memcpy(p, buf, 128);
        card_flag[s] = 0x00;
        card_dirty[s] = 1;
        card_idle[s] = 0;
    } else {
        memcpy(buf, p, 128);
    }
    return 1;
}

void psx_memcard_flush(void) {
    for (int s = 0; s < 2; s++) if (card_loaded[s] && card_dirty[s]) card_save(s);
}

/* Intercambia un byte con la memory card (protocolo SIO0, dirección 81h).
 * first=1 en el byte de dirección. *more=0 cuando la tarjeta termina. */
uint8_t memcard_exchange(int s, int first, uint8_t tx, int *more) {
    *more = 1;
    if (first) { card_load(s); mc[s].step = 0; return 0xFF; }
    int st = mc[s].step++;
    if (st == 0) {
        mc[s].cmd = tx;
        if (tx != 'R' && tx != 'W' && tx != 'S') { *more = 0; return card_flag[s]; }
        return card_flag[s];
    }
    if (st == 1) return 0x5A;
    if (st == 2) return 0x5D;
    if (mc[s].cmd == 'S') {
        static const uint8_t id[] = { 0x5C, 0x5D, 0x04, 0x00, 0x00, 0x80 };
        if (st - 3 == 5) *more = 0;
        return id[(st - 3) < 6 ? st - 3 : 5];
    }
    if (st == 3) { mc[s].sector = (uint16_t)(tx << 8); mc[s].chk = tx; return 0x00; }
    if (st == 4) { mc[s].sector |= tx; mc[s].chk ^= tx; mc[s].i = 0; return (uint8_t)(mc[s].sector >> 8); }
    uint32_t base = (uint32_t)(mc[s].sector & 0x3FF) * 128;
    if (mc[s].cmd == 'R') {
        switch (st) {
        case 5: return 0x5C;
        case 6: return 0x5D;
        case 7: return (uint8_t)(mc[s].sector >> 8);
        case 8: return (uint8_t)mc[s].sector;
        default:
            if (st < 9 + 128) { uint8_t d = card[s][base + (st - 9)]; mc[s].chk ^= d; return d; }
            if (st == 9 + 128) return mc[s].chk;
            *more = 0;
            return 0x47;
        }
    }
    /* escritura */
    if (st < 5 + 128) { card[s][base + (st - 5)] = tx; mc[s].chk ^= tx; return 0x00; }
    if (st == 5 + 128) { int ok = (tx == mc[s].chk); mc[s].chk = (uint8_t)ok; return 0x00; }
    if (st == 6 + 128) return 0x5C;
    if (st == 7 + 128) return 0x5D;
    *more = 0;
    card_flag[s] = 0x00;
    card_dirty[s] = 1;
    card_idle[s] = 0;   /* se guarda en el disco duro cuando el juego termina de escribir */
    return mc[s].chk ? 0x47 : 0x4E;
}
