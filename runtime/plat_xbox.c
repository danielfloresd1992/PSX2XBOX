/* Plataforma Xbox original (nxdk): video 640x480x32 dibujado por la GPU NV2A
 * (pbkit, ver gpu_nv2a.c), mando por SDL2, sincronización a 50/60 Hz y
 * archivos en D:\ (la carpeta del juego en el disco duro: ahí van
 * controles.ini y las memory cards). */
#include "psxrt.h"
#include "gpu_backend.h"
#include <pbkit/pbkit.h>
#include <hal/video.h>
#include <hal/debug.h>
#include <hal/xbox.h>
#include <windows.h>
#include <xboxkrnl/xboxkrnl.h>
#include <nxdk/mount.h>
#include <SDL.h>
#include <stdio.h>
#include <string.h>

plat_input_t plat_input;
static SDL_GameController *pad;
static int console_mode = 1;          /* texto de la BIOS en pantalla hasta que el juego encienda el video */
static ULONGLONG perf_freq, next_frame_time;
static char line[256];
static int line_len;

void plat_init(void) {
    XVideoSetMode(640, 480, 32, REFRESH_DEFAULT);
    pb_size(2 * 1024 * 1024);           /* pushbuffer de la NV2A: 2 MB */
    int err = pb_init();
    if (err) {
        debugPrint("No se pudo iniciar la GPU NV2A (pb_init = %d).\nVolviendo al dashboard en 10 s...\n", err);
        Sleep(10000);
        XLaunchXBE(NULL);
    }
    pb_show_debug_screen();             /* texto de la BIOS hasta que el juego encienda el video */
    gpub_init();
    SDL_Init(SDL_INIT_GAMECONTROLLER);
    perf_freq = KeQueryPerformanceFrequency();
    next_frame_time = KeQueryPerformanceCounter();
    debugPrint("PSX2XBOX - desarrollado por raterito66\n");
}

void plat_putchar(int c) {
    if (c == '\n' || line_len >= (int)sizeof(line) - 1) {
        line[line_len] = 0;
        if (console_mode) debugPrint("%s\n", line);
        line_len = 0;
        return;
    }
    line[line_len++] = (char)c;
}

/* D:\ es la carpeta (o la ISO) desde la que se lanzó el XBE. Si es de solo
 * lectura (XISO o DVD), las memory cards se guardan en E:\UDATA\PSX2XBOX\<juego>. */
static int save_on_e = -1;
static char save_dir[96];

static int is_save_file(const char *name) {
    size_t n = strlen(name);
    return n > 4 && (!strcmp(name + n - 4, ".mcd") || !strcmp(name + n - 4, ".MCD"));
}

const char *plat_data_path(const char *name, char *buf, int size) {
    if (is_save_file(name)) {
        if (save_on_e < 0) {
            /* ¿se puede escribir en D:? */
            FILE *t = fopen("D:\\psx2xbox.tmp", "wb");
            save_on_e = (t == NULL);
            if (t) { fclose(t); remove("D:\\psx2xbox.tmp"); }
            if (save_on_e) {
                if (!nxIsDriveMounted('E')) nxMountDrive('E', "\\Device\\Harddisk0\\Partition1\\");
                CreateDirectoryA("E:\\UDATA", NULL);
                CreateDirectoryA("E:\\UDATA\\PSX2XBOX", NULL);
                snprintf(save_dir, sizeof(save_dir), "E:\\UDATA\\PSX2XBOX\\%s", psx_game_id);
                CreateDirectoryA(save_dir, NULL);
            }
        }
        if (save_on_e) { snprintf(buf, size, "%s\\%s", save_dir, name); return buf; }
    }
    snprintf(buf, size, "D:\\%s", name);
    return buf;
}

/* En cada VBlank la NV2A escala la zona visible de la VRAM al back buffer */
static void present(void) {
    gpu_display_t d;
    gpu_get_display(&d);
    if (console_mode) {
        if (!d.enabled) return;
        console_mode = 0;
        pb_show_front_screen();
    }
    gpub_present(&d);
}

static void read_pad(void) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_CONTROLLERDEVICEADDED && !pad) pad = SDL_GameControllerOpen(e.cdevice.which);
        else if (e.type == SDL_CONTROLLERDEVICEREMOVED && pad && pad == SDL_GameControllerFromInstanceID(e.cdevice.which)) {
            SDL_GameControllerClose(pad); pad = NULL;
        }
    }
    SDL_GameControllerUpdate();
    uint32_t r = 0;
    if (pad) {
        static const struct { int sdl, xb; } bm[] = {
            { SDL_CONTROLLER_BUTTON_A, XB_A }, { SDL_CONTROLLER_BUTTON_B, XB_B },
            { SDL_CONTROLLER_BUTTON_X, XB_X }, { SDL_CONTROLLER_BUTTON_Y, XB_Y },
            { SDL_CONTROLLER_BUTTON_LEFTSHOULDER, XB_WHITE }, { SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, XB_BLACK },
            { SDL_CONTROLLER_BUTTON_START, XB_START }, { SDL_CONTROLLER_BUTTON_BACK, XB_BACK },
            { SDL_CONTROLLER_BUTTON_LEFTSTICK, XB_LTHUMB }, { SDL_CONTROLLER_BUTTON_RIGHTSTICK, XB_RTHUMB },
            { SDL_CONTROLLER_BUTTON_DPAD_UP, XB_DUP }, { SDL_CONTROLLER_BUTTON_DPAD_DOWN, XB_DDOWN },
            { SDL_CONTROLLER_BUTTON_DPAD_LEFT, XB_DLEFT }, { SDL_CONTROLLER_BUTTON_DPAD_RIGHT, XB_DRIGHT },
        };
        for (unsigned i = 0; i < sizeof(bm) / sizeof(bm[0]); i++)
            if (SDL_GameControllerGetButton(pad, bm[i].sdl)) r |= 1u << bm[i].xb;
        if (SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 12000) r |= 1u << XB_LT;
        if (SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 12000) r |= 1u << XB_RT;
        int lx = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX), ly = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY);
        int rx = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTX), ry = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_RIGHTY);
        const int dz = 14000;
        if (ly < -dz) r |= 1u << XB_LS_UP;    if (ly > dz) r |= 1u << XB_LS_DOWN;
        if (lx < -dz) r |= 1u << XB_LS_LEFT;  if (lx > dz) r |= 1u << XB_LS_RIGHT;
        if (ry < -dz) r |= 1u << XB_RS_UP;    if (ry > dz) r |= 1u << XB_RS_DOWN;
        if (rx < -dz) r |= 1u << XB_RS_LEFT;  if (rx > dz) r |= 1u << XB_RS_RIGHT;
    }
    plat_input.raw = r;
}

void plat_frame(void) {
    present();
    read_pad();
    psx_pad_update();
    /* sincronizar a la velocidad real (50 Hz PAL / 60 Hz NTSC) */
    gpu_display_t d;
    gpu_get_display(&d);
    ULONGLONG period = perf_freq / (d.pal ? 50 : 60);
    next_frame_time += period;
    ULONGLONG now = KeQueryPerformanceCounter();
    if (now > next_frame_time + period * 4) next_frame_time = now;   /* vamos atrasados: no acumular */
    while (KeQueryPerformanceCounter() < next_frame_time) {
        if (next_frame_time - KeQueryPerformanceCounter() > perf_freq / 500) Sleep(1);
    }
}

void plat_shutdown(int code) {
    (void)code;
    psx_memcard_flush();
    XLaunchXBE(NULL);   /* volver al dashboard */
}

/* El código recompilado anida llamadas igual que el juego original (y algo
 * más por las llamadas de cola), así que corre en un hilo con pila grande. */
static int run_code;
static DWORD WINAPI game_thread(LPVOID arg) {
    (void)arg;
    run_code = psx_run();
    return 0;
}

int main(void) {
    plat_init();
    psx_config_load();
    HANDLE th = CreateThread(NULL, 16 * 1024 * 1024, game_thread, NULL, 0, NULL);
    if (th) { WaitForSingleObject(th, INFINITE); CloseHandle(th); }
    else run_code = psx_run();
    if (console_mode) {
        debugPrint("\nPrograma terminado (codigo %d). Volviendo al dashboard en 10 s...\n", run_code);
        psx_memcard_flush();
        Sleep(10000);
    }
    plat_shutdown(run_code);
    return run_code;
}
