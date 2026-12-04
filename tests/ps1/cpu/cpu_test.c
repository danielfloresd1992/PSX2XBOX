/* Prueba de CPU: se compila para PS1 y también de forma nativa en el PC.
   Ambas salidas deben ser idénticas línea por línea. */
#ifdef NATIVE
#include <stdio.h>
#include <string.h>
typedef unsigned int u32; typedef int s32; typedef unsigned short u16; typedef short s16; typedef unsigned char u8; typedef signed char s8;
#else
#include "../sdk/psx.h"
typedef signed char s8;
static void *memcpy(void *d, const void *s, unsigned n) { u8 *a = d; const u8 *b = s; while (n--) *a++ = *b++; return d; }
#endif

static u32 seed = 0x12345678;
static u32 rnd(void) { seed = seed * 1103515245u + 12345u; return seed ^ (seed >> 13); }

static u32 h = 0x811C9DC5u;
static void mix(u32 v) { h ^= v; h *= 16777619u; h ^= h >> 7; }

__attribute__((noinline)) static s32 fib(s32 n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }

__attribute__((noinline)) static u32 sw(u32 x) {
    switch (x & 15) {
    case 0: return 11; case 1: return 0x2345; case 2: return x * 3; case 3: return x ^ 0xFF;
    case 4: return 7; case 5: return x >> 3; case 6: return 0xDEAD; case 7: return x + 99;
    case 8: return 1; case 9: return x << 2; case 10: return 0xBEEF; case 11: return ~x;
    default: return 0x55;
    }
}

static u32 op_add(u32 a, u32 b) { return a + b; }
static u32 op_sub(u32 a, u32 b) { return a - b; }
static u32 op_xor(u32 a, u32 b) { return a ^ b; }
static u32 op_nor(u32 a, u32 b) { return ~(a | b); }
static u32 (*const ops[4])(u32, u32) = { op_add, op_sub, op_xor, op_nor };

struct __attribute__((packed)) Packed { u8 pad; u32 val; u16 half; };

int main(void) {
    int i;
    printf("== prueba de CPU ==\n");

    /* 1. Aritmética y lógica */
    for (i = 0; i < 200; i++) {
        u32 a = rnd(), b = rnd(); s32 sa = (s32)a, sb = (s32)b;
        mix(a + b); mix(a - b); mix(a & b); mix(a | b); mix(a ^ b); mix(~(a | b));
        mix(a << (b & 31)); mix(a >> (b & 31)); mix((u32)(sa >> (b & 31)));
        mix(a << 7); mix(a >> 11); mix((u32)(sa >> 19));
        mix(sa < sb); mix(a < b); mix(sa < -5); mix(a < 1000u);
    }
    printf("aritmetica   %08x\n", h);

    /* 2. Multiplicación y división */
    h = 0x811C9DC5u;
    for (i = 0; i < 200; i++) {
        u32 a = rnd(), b = rnd() | 1; s32 sa = (s32)a, sb = (s32)b;
        unsigned long long pu = (unsigned long long)a * b;
        long long ps = (long long)sa * sb;
        mix((u32)pu); mix((u32)(pu >> 32)); mix((u32)ps); mix((u32)((unsigned long long)ps >> 32));
        mix(a / b); mix(a % b);
        if (!(sa == (s32)0x80000000 && sb == -1)) { mix((u32)(sa / sb)); mix((u32)(sa % sb)); }
        mix((a & 0xFFFF) / ((b & 0xFF) | 1));
    }
    printf("mul/div      %08x\n", h);

    /* 3. Memoria: bytes, halfwords con signo, accesos desalineados */
    {
        static u8 buf[64]; static struct Packed pk[8];
        h = 0x811C9DC5u;
        for (i = 0; i < 64; i++) buf[i] = (u8)(rnd() >> 5);
        for (i = 0; i < 60; i++) {
            u32 v; memcpy(&v, buf + i, 4); mix(v);
            mix((u32)(s32)(s8)buf[i]); mix((u32)(s32)*(s16 *)(buf + (i & ~1)));
            mix(*(u16 *)(buf + (i & ~1)));
        }
        for (i = 0; i < 8; i++) { pk[i].pad = (u8)i; pk[i].val = rnd(); pk[i].half = (u16)rnd(); }
        for (i = 0; i < 8; i++) { mix(pk[i].val); mix(pk[i].half); pk[i].val += 3; mix(pk[i].val); }
        printf("memoria      %08x\n", h);
    }

    /* 4. Control de flujo: switch (tabla de saltos), punteros a función, recursión */
    h = 0x811C9DC5u;
    for (i = 0; i < 100; i++) { u32 a = rnd(); mix(sw(a)); mix(ops[a & 3](a, rnd())); }
    mix((u32)fib(18));
    printf("flujo        %08x\n", h);
    printf("fib(18)      %d\n", fib(18));
    printf("texto        %s|%c|%5d|%-4x|%u\n", "hola", 'Z', -42, 0xAB, 3000000000u);
    return 7;
}
