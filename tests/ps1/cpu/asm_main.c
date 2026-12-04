#include "../sdk/psx.h"
void asm_test(u32 *out);
#define N 18
static const u32 expected[N] = { 5, 1, 5, 0xFFFFFFFF, 1234, 1, (u32)-77, 0x80000000, 0, 0xFFFFFFFF, 99, 10, 0x01000000, 7,
                                 30, 0, 3, 0 };
int main(void) {
    static u32 out[N + 2]; int i, ok = 0;
    asm_test(out);
    for (i = 0; i < N; i++) {
        int pass = (out[i] == expected[i]);
        printf("caso %2d: %08x %s\n", i, out[i], pass ? "OK" : "FALLA");
        ok += pass;
    }
    printf("resultado: %d/%d\n", ok, N);
    return ok == N ? 0 : 1;
}
