# printf de la BIOS (A0:3Fh) — los argumentos ya están en a0..a3/pila
.set noreorder
.global printf
printf:
    li   $t2, 0xA0
    jr   $t2
    li   $t1, 0x3F
