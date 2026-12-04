/* Definiciones mínimas de hardware de PS1 para programas de prueba */
#ifndef PSX_H
#define PSX_H
typedef unsigned int u32; typedef int s32; typedef unsigned short u16; typedef short s16; typedef unsigned char u8;
#define IO32(a) (*(volatile u32*)(a))
#define GP0 IO32(0x1F801810)
#define GP1 IO32(0x1F801814)
#define I_STAT IO32(0x1F801070)
#define I_MASK IO32(0x1F801074)
#define DPCR IO32(0x1F8010F0)
#define DMA_MADR(c) IO32(0x1F801080 + (c)*16)
#define DMA_BCR(c)  IO32(0x1F801084 + (c)*16)
#define DMA_CHCR(c) IO32(0x1F801088 + (c)*16)

/* Llamadas a la BIOS (tabla A0) */
static inline int bios_a0(int fn, int a0, int a1, int a2, int a3) {
    register int r_a0 asm("a0") = a0; register int r_a1 asm("a1") = a1;
    register int r_a2 asm("a2") = a2; register int r_a3 asm("a3") = a3;
    register int r_t1 asm("t1") = fn; register int r_v0 asm("v0");
    asm volatile("li $t2, 0xA0\n jalr $t2\n nop" : "=r"(r_v0), "+r"(r_a0), "+r"(r_a1), "+r"(r_a2), "+r"(r_a3), "+r"(r_t1)
                 : : "t2", "t3", "t4", "t5", "t6", "t7", "t8", "t9", "v1", "ra", "memory");
    return r_v0;
}
/* Llamada genérica a la BIOS: vec = 0xA0, 0xB0 o 0xC0 */
static inline int bios_call(int vec, int fn, int a0, int a1, int a2, int a3) {
    register int r_a0 asm("a0") = a0; register int r_a1 asm("a1") = a1;
    register int r_a2 asm("a2") = a2; register int r_a3 asm("a3") = a3;
    register int r_t1 asm("t1") = fn; register int r_t2 asm("t2") = vec; register int r_v0 asm("v0");
    asm volatile("jalr $t2\n nop" : "=r"(r_v0), "+r"(r_a0), "+r"(r_a1), "+r"(r_a2), "+r"(r_a3), "+r"(r_t1), "+r"(r_t2)
                 : : "t0", "t3", "t4", "t5", "t6", "t7", "t8", "t9", "v1", "ra", "memory");
    return r_v0;
}
#define A0(fn, a, b, c, d) bios_call(0xA0, fn, (int)(a), (int)(b), (int)(c), (int)(d))
#define B0(fn, a, b, c, d) bios_call(0xB0, fn, (int)(a), (int)(b), (int)(c), (int)(d))
#define C0(fn, a, b, c, d) bios_call(0xC0, fn, (int)(a), (int)(b), (int)(c), (int)(d))
/* syscall(1) = EnterCriticalSection, syscall(2) = ExitCriticalSection */
static inline int psx_syscall(int n) {
    register int r_a0 asm("a0") = n; register int r_v0 asm("v0");
    asm volatile("syscall" : "=r"(r_v0), "+r"(r_a0) : : "v1", "memory");
    return r_v0;
}
int printf(const char *fmt, ...);
#endif
