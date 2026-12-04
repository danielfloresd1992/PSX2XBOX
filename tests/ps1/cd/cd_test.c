/* Prueba del CD-ROM: lee sectores con los registros del controlador (como libcd),
 * por el puerto de datos y por DMA3, y busca SYSTEM.CNF en el directorio raíz. */
#include "../sdk/psx.h"
#define CD8(n) (*(volatile u8 *)(0x1F801800 + (n)))

static u8 rsp[16];
static u8 buf[2048], buf2[2048];

static int wait_irq(void) {
    int irq;
    CD8(0) = 1;
    while (!((irq = CD8(3)) & 7)) ;
    irq &= 7;
    int n = 0;
    while ((CD8(0) & 0x20) && n < 16) rsp[n++] = CD8(1);
    CD8(0) = 1; CD8(3) = 0x07;               /* reconocer */
    return irq;
}

static int cmd(u8 c, const u8 *p, int np) {
    CD8(0) = 0;
    for (int i = 0; i < np; i++) CD8(2) = p[i];
    CD8(1) = c;
    return wait_irq();
}

static u8 bcd(int v) { return (u8)(((v / 10) << 4) | (v % 10)); }

static int read_sector(int lba, u8 *dst, int use_dma) {
    int a = lba + 150;
    u8 loc[3] = { bcd(a / 4500), bcd((a / 75) % 60), bcd(a % 75) };
    if (cmd(0x02, loc, 3) != 3) return -1;
    if (cmd(0x06, 0, 0) != 3) return -2;
    if (wait_irq() != 1) return -3;          /* INT1: sector listo */
    CD8(0) = 0; CD8(3) = 0x80;               /* pedir datos */
    if (use_dma) {
        DPCR |= 0x8000;                      /* habilitar DMA3 */
        DMA_MADR(3) = (u32)dst;
        DMA_BCR(3) = 512;                    /* 512 palabras = 2048 bytes */
        DMA_CHCR(3) = 0x11000000;
        while (DMA_CHCR(3) & 0x01000000) ;
    } else {
        for (int i = 0; i < 2048; i++) dst[i] = CD8(2);
    }
    cmd(0x09, 0, 0); wait_irq();             /* Pause: INT3 + INT2 */
    return 0;
}

int main(void) {
    CD8(0) = 1; CD8(3) = 0x1F; CD8(2) = 0x1F;  /* reconocer todo y habilitar IRQs */
    cmd(0x01, 0, 0);
    printf("getstat: %02x\n", rsp[0]);
    cmd(0x1A, 0, 0); wait_irq();
    printf("getid: %c%c%c%c\n", rsp[4], rsp[5], rsp[6], rsp[7]);
    u8 m = 0x80; cmd(0x0E, &m, 1);
    int r = read_sector(16, buf, 0);
    printf("pvd: %d %c%c%c%c%c\n", r, buf[1], buf[2], buf[3], buf[4], buf[5]);
    int root = buf[156 + 2] | (buf[156 + 3] << 8) | (buf[156 + 4] << 16);
    r = read_sector(root, buf2, 1);
    int found = 0;
    for (int p = 0; p < 2048 - 40 && buf2[p]; p += buf2[p])
        if (buf2[p + 32] >= 10 && buf2[p + 33] == 'S' && buf2[p + 34] == 'Y' && buf2[p + 35] == 'S') found = 1;
    printf("raiz por dma: %d lba %d system.cnf %s\n", r, root, found ? "encontrado" : "NO");
    return found ? 0 : 1;
}
