/* Plataforma "host" (PC Linux/Windows) para probar el build sin el Xbox.
 * Corre sin ventana: imprime la salida de texto y puede guardar fotogramas
 * como imágenes PPM (variables PSX_FRAMES=N y PSX_DUMP=prefijo). */
#include "psxrt.h"
#include <stdio.h>
#include <stdlib.h>

plat_input_t plat_input;
static long frame_no, max_frames = 600, dump_every = 0;
static const char *dump_prefix = "frame";
static uint32_t held_buttons;   /* PSX_BUTTONS: pulsados todo el tiempo */

/* PSX_PRESS="botones@fotograma+duración,...": pulsaciones programadas, p. ej.
 * "0x100@2550+10" pulsa START (XB_START = bit 8) del fotograma 2550 al 2559 */
#define MAX_PRESS 32
static struct { uint32_t mask; long from, len; } press[MAX_PRESS];
static int n_press;

static void parse_presses(const char *s) {
    while (*s && n_press < MAX_PRESS) {
        char *end;
        uint32_t mask = (uint32_t)strtoul(s, &end, 0);
        long from = 0, len = 1;
        if (*end == '@') from = strtol(end + 1, &end, 10);
        if (*end == '+') len = strtol(end + 1, &end, 10);
        press[n_press].mask = mask; press[n_press].from = from; press[n_press].len = len;
        n_press++;
        while (*end && *end != ',') end++;
        s = *end ? end + 1 : end;
    }
}

void plat_init(void) {
    const char *e;
    if ((e = getenv("PSX_FRAMES"))) max_frames = atol(e);
    if ((e = getenv("PSX_DUMP_EVERY"))) dump_every = atol(e);
    if ((e = getenv("PSX_DUMP"))) dump_prefix = e;
    { extern int psx_force_interp; if (getenv("PSX_INTERP")) psx_force_interp = 1; }
    if ((e = getenv("PSX_BUTTONS"))) held_buttons = (uint32_t)strtoul(e, NULL, 0);
    if ((e = getenv("PSX_PRESS"))) parse_presses(e);
    plat_input.raw = held_buttons;
}

void plat_putchar(int c) { fputc(c, stdout); if (c == '\n') fflush(stdout); }

/* Convierte la zona visible de la VRAM a RGB y la guarda en PPM */
static void dump_frame(const char *path) {
    gpu_display_t d;
    gpu_get_display(&d);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", d.w, d.h);
    for (int y = 0; y < d.h; y++)
        for (int x = 0; x < d.w; x++) {
            uint8_t rgb[3];
            if (d.rgb24) {
                const uint8_t *row = (const uint8_t *)&gpu_vram[((d.y + y) & 511) * 1024];
                int bx = (d.x * 2 + x * 3) & 2047;
                rgb[0] = row[bx]; rgb[1] = row[(bx + 1) & 2047]; rgb[2] = row[(bx + 2) & 2047];
            } else {
                uint16_t p = gpu_vram[((d.y + y) & 511) * 1024 + ((d.x + x) & 1023)];
                rgb[0] = (p & 31) << 3; rgb[1] = ((p >> 5) & 31) << 3; rgb[2] = ((p >> 10) & 31) << 3;
            }
            fwrite(rgb, 1, 3, f);
        }
    fclose(f);
}

void plat_frame(void) {
    frame_no++;
    if (dump_every && frame_no % dump_every == 0) {
        char path[256];
        snprintf(path, sizeof(path), "%s_%05ld.ppm", dump_prefix, frame_no);
        dump_frame(path);
    }
    if (max_frames && frame_no >= max_frames) {
        char path[256];
        snprintf(path, sizeof(path), "%s_final.ppm", dump_prefix);
        dump_frame(path);
        plat_input.quit = 1;
    }
    plat_input.raw = held_buttons;
    for (int i = 0; i < n_press; i++)
        if (frame_no >= press[i].from && frame_no < press[i].from + press[i].len) plat_input.raw |= press[i].mask;
    psx_pad_update();
}

const char *plat_data_path(const char *name, char *buf, int size) {
    snprintf(buf, size, "%s", name);
    return buf;
}

void plat_shutdown(int code) { (void)code; }

int main(void) {
    plat_init();
    psx_config_load();
    int code = psx_run();
    psx_memcard_flush();
    plat_shutdown(code);
    return code;
}
