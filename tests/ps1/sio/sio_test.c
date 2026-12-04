/* Prueba de mando y memory card por el puerto SIO0 (como lo hacen los juegos). */
#include "../sdk/psx.h"
#define JOY_DATA (*(volatile u8 *)0x1F801040)
#define JOY_STAT (*(volatile u16 *)0x1F801044)
#define JOY_MODE (*(volatile u16 *)0x1F801048)
#define JOY_CTRL (*(volatile u16 *)0x1F80104A)
#define JOY_BAUD (*(volatile u16 *)0x1F80104E)

static u8 xchg(u8 b) { JOY_DATA = b; while (!(JOY_STAT & 2)) ; return JOY_DATA; }
static void select_slot(int slot) { JOY_CTRL = 0x0003 | (slot ? 0x2000 : 0); }
static void deselect(void) { JOY_CTRL = 0; }

static u16 read_pad(void) {
    select_slot(0);
    xchg(0x01);
    u8 id = xchg(0x42); u8 z = xchg(0); u8 lo = xchg(0); u8 hi = xchg(0);
    deselect();
    if (id != 0x41 || z != 0x5A) return 0xFFFF;
    return (u16)(lo | (hi << 8));
}

static int card_write(int slot, int sector, const u8 *data) {
    select_slot(slot);
    xchg(0x81); xchg('W'); xchg(0); xchg(0);
    u8 chk = (sector >> 8) ^ (sector & 0xFF);
    xchg(sector >> 8); xchg(sector & 0xFF);
    for (int i = 0; i < 128; i++) { xchg(data[i]); chk ^= data[i]; }
    xchg(chk); xchg(0); xchg(0);
    u8 end = xchg(0);
    deselect();
    return end;
}

static int card_read(int slot, int sector, u8 *data) {
    select_slot(slot);
    xchg(0x81); xchg('R'); xchg(0); xchg(0);
    xchg(sector >> 8); xchg(sector & 0xFF);
    xchg(0); xchg(0); xchg(0); xchg(0);
    for (int i = 0; i < 128; i++) data[i] = xchg(0);
    xchg(0);
    u8 end = xchg(0);
    deselect();
    return end;
}

int main(void) {
    static u8 buf[128], back[128];
    JOY_MODE = 0x0D; JOY_BAUD = 0x88;
    for (int f = 0; f < 2; f++) { while (!(I_STAT & 1)) ; I_STAT = ~1u; }   /* el mando se muestrea en cada VBlank */
    u16 pad = read_pad();
    printf("mando: %04x (pulsados: %s%s%s%s)\n", pad, (pad & 0x4000) ? "" : "CRUZ ", (pad & 0x2000) ? "" : "CIRCULO ",
           (pad & 0x0008) ? "" : "START ", (pad & 0x0010) ? "" : "ARRIBA ");
    printf("lectura sector 0: %c\n", card_read(0, 0, back));
    printf("cabecera tarjeta: %c%c\n", back[0], back[1]);
    for (int i = 0; i < 128; i++) buf[i] = (u8)(i * 7 + 3);
    printf("escritura sector 100: %c\n", card_write(0, 100, buf));
    printf("lectura sector 100: %c\n", card_read(0, 100, back));
    int ok = 1;
    for (int i = 0; i < 128; i++) if (back[i] != buf[i]) ok = 0;
    printf("memory card: %s\n", ok ? "datos verificados OK" : "ERROR");
    /* esperar ~60 cuadros para que el runtime guarde la tarjeta en disco */
    for (int f = 0; f < 60; f++) { while (!(I_STAT & 1)) ; I_STAT = ~1u; }
    return ok ? 0 : 1;
}
