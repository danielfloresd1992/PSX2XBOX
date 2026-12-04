/* Prueba del kernel HLE: interrupciones como las usan libetc/libcd/libapi
 * (HookEntryInt + ReturnFromException, SysEnqIntRP, eventos RCnt, InitPad,
 * memory card por la BIOS). Imprime "resultado: N/N". */
#include "../sdk/psx.h"

void start_intr(void);   /* irq_asm.s */
void my_handler(void);   /* irq_asm.s */
volatile u32 my_count;
u32 orig_vec[4];
#define VEC ((volatile u32 *)0x80000080)
u32 intr_buf[12];
u32 intr_stack[256];

volatile int vbl, ints_total, chain_first, chain_second, chain_arg_ok, cb_count, tmr_count;
#define T2_MODE IO32(0x1F801124)
#define T2_TGT  IO32(0x1F801128)
volatile int iters = 1500000;
u32 chain_node[4];
u8 pad1[34], pad2[34];
u8 card_out[128], card_in[128];

/* Llamada desde la salida personalizada, con la pila propia */
void trap_intr(void) {
    u32 s = I_STAT & I_MASK;
    ints_total++;
    if (s & 1) vbl++;
    I_STAT = ~s;
    B0(0x17, 0, 0, 0, 0);   /* ReturnFromException: no vuelve */
    for (;;) {}
}

static int first_fn(void) { chain_first++; return (I_STAT & I_MASK & 1) ? 0x55 : 0; }
static void second_fn(int v) { chain_second++; if (v == 0x55) chain_arg_ok++; }
static void ev_func(void) { cb_count++; }
static void tmr_func(void) { tmr_count++; }

static __attribute__((noinline)) void work(int n, u32 *ox, u32 *oy) {
    u32 x = 1, y = 0;
    for (int i = 0; i < n; i++) { x = x * 1103515245u + 12345u; y ^= x >> 7; y = (y << 3) | (y >> 29); }
    *ox = x; *oy = y;
}

static void wait_vbl(int n) { int t = vbl; while (vbl < t + n) {} }

int main(void) {
    int pass = 0, total = 0;
#define T(name, cond) do { total++; if (cond) pass++; else printf("FALLA: %s\n", name); } while (0)

    psx_syscall(1);   /* EnterCriticalSection */
    I_MASK = 0;
    start_intr();
    int old = C0(0x0A, 3, 0, 0, 0);   /* ChangeClearRCnt(3, 0): VBlank lo reconoce trap_intr */
    T("ChangeClearRCnt devuelve el valor anterior", old == 1);

    chain_node[0] = 0; chain_node[1] = (u32)second_fn; chain_node[2] = (u32)first_fn; chain_node[3] = 0;
    C0(0x02, 1, chain_node, 0, 0);    /* SysEnqIntRP(1, nodo) */

    int ev_vb = B0(0x08, 0xF2000003, 0x0002, 0x2000, 0);        /* OpenEvent(RCntCNT3, EvSpINT, EvMdNOINTR) */
    int ev_fn = B0(0x08, 0xF2000003, 0x0002, 0x1000, ev_func);  /* ... EvMdINTR con función */
    B0(0x0C, ev_vb, 0, 0, 0);
    B0(0x0C, ev_fn, 0, 0, 0);

    B0(0x12, pad1, 34, pad2, 34);     /* InitPad */
    B0(0x13, 0, 0, 0, 0);             /* StartPad */
    B0(0x5B, 0, 0, 0, 0);             /* ChangeClearPad(0) */

    I_MASK = 1;
    psx_syscall(2);   /* ExitCriticalSection */

    /* Mismo cálculo con IRQ activas y sin ellas: los registros no deben cambiar */
    u32 x1, y1, x2, y2;
    work(iters, &x1, &y1);
    int during = vbl;
    psx_syscall(1);
    work(iters, &x2, &y2);
    psx_syscall(2);
    T("VBlank por la salida de HookEntryInt", during >= 3);
    T("registros intactos tras las IRQ", x1 == x2 && y1 == y2);
    T("cadena de SysEnqIntRP", chain_first > 0 && chain_second > 0 && chain_arg_ok == chain_second);
    T("evento con función (EvMdINTR)", cb_count > 0);
    T("WaitEvent", B0(0x0A, ev_vb, 0, 0, 0) == 1);

    int ev_us = B0(0x08, 0xF0001234, 0x0040, 0x2000, 0);
    B0(0x0C, ev_us, 0, 0, 0);
    int t0 = B0(0x0B, ev_us, 0, 0, 0);
    B0(0x07, 0xF0001234, 0x0040, 0, 0);   /* DeliverEvent */
    int t1 = B0(0x0B, ev_us, 0, 0, 0);
    int t2 = B0(0x0B, ev_us, 0, 0, 0);
    T("DeliverEvent/TestEvent", t0 == 0 && t1 == 1 && t2 == 0);
    B0(0x09, ev_us, 0, 0, 0);             /* CloseEvent */

    wait_vbl(2);
    T("InitPad: mando digital en el puerto 1", pad1[0] == 0x00 && pad1[1] == 0x41 && pad1[2] == 0xFF && pad1[3] == 0xFF);
    T("InitPad: puerto 2 vacío", pad2[0] == 0xFF);

    /* Memory card por la BIOS */
    int sw_ioe = B0(0x08, 0xF4000001, 0x0004, 0x2000, 0);
    int sw_tmo = B0(0x08, 0xF4000001, 0x0100, 0x2000, 0);
    B0(0x0C, sw_ioe, 0, 0, 0);
    B0(0x0C, sw_tmo, 0, 0, 0);
    B0(0x4A, 0, 0, 0, 0);   /* InitCard */
    B0(0x4B, 0, 0, 0, 0);   /* StartCard */
    for (int k = 0; k < 128; k++) card_out[k] = (u8)(k * 7 + 3);
    B0(0x4E, 0x00, 200, card_out, 0);     /* _card_write(puerto 1, sector 200) */
    int w1 = B0(0x0A, sw_ioe, 0, 0, 0);
    B0(0x4F, 0x00, 200, card_in, 0);      /* _card_read */
    int w2 = B0(0x0A, sw_ioe, 0, 0, 0);
    int same = 1;
    for (int k = 0; k < 128; k++) if (card_in[k] != card_out[k]) same = 0;
    T("memory card: escribir y leer sector", w1 == 1 && w2 == 1 && same);
    B0(0x4D, 0x01, 0, 0, 0);              /* _card_info de un multitap: no hay */
    T("memory card: sin multitap -> timeout", B0(0x0B, sw_tmo, 0, 0, 0) == 1);

    /* Root counter 2 (reloj/8, objetivo 1000h, IRQ repetida) -> evento RCntCNT2 con función.
     * 10 VBlank = 5644800 ciclos / (1001h * 8) = unas 172 IRQ */
    int ev_t2 = B0(0x08, 0xF2000002, 0x0002, 0x1000, tmr_func);
    B0(0x0C, ev_t2, 0, 0, 0);
    T2_TGT = 0x1000;
    T2_MODE = 0x258;
    I_MASK = I_MASK | 0x40;
    wait_vbl(10);
    I_MASK = I_MASK & ~0x40;
    T2_MODE = 0;
    T("timer 2: IRQ y evento RCntCNT2", tmr_count > 120 && tmr_count < 240);

    /* Manejador propio en 0x80 que encadena con la BIOS por la copia del vector */
    psx_syscall(1);
    for (int k = 0; k < 4; k++) orig_vec[k] = VEC[k];
    u32 h = (u32)my_handler;
    VEC[0] = 0x3C1A0000 | ((h + 0x8000) >> 16);   /* lui k0, %hi */
    VEC[1] = 0x275A0000 | (h & 0xFFFF);           /* addiu k0, k0, %lo */
    VEC[2] = 0x03400008;                          /* jr k0 */
    VEC[3] = 0;
    A0(0x44, 0, 0, 0, 0);                         /* FlushCache */
    psx_syscall(2);                               /* pasa por my_handler -> BIOS */
    int ec = psx_syscall(1);                      /* EnterCriticalSection: 1 = estaban activadas */
    psx_syscall(2);
    int v0c = vbl;
    wait_vbl(5);
    psx_syscall(1);
    for (int k = 0; k < 4; k++) VEC[k] = orig_vec[k];
    A0(0x44, 0, 0, 0, 0);
    psx_syscall(2);
    T("manejador propio que encadena con la BIOS", my_count > 5 && vbl >= v0c + 5 && ec == 1);

    printf("irq: vblank=%d irq=%d cadena=%d/%d func=%d timer2=%d propio=%d\n", vbl, ints_total, chain_first, chain_second, cb_count, tmr_count, (int)my_count);
    printf("resultado: %d/%d\n", pass, total);
    return 0;
}
