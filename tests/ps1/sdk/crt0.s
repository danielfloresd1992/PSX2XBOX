# Arranque mínimo para programas de prueba de PS1 (sin SDK).
.set noreorder
.section .text.start
.global _start
_start:
    la    $gp, _gp
    la    $sp, 0x801FFF00
    # limpiar .bss
    la    $t0, __bss_start
    la    $t1, __bss_end
1:  beq   $t0, $t1, 2f
    nop
    sw    $zero, 0($t0)
    b     1b
    addiu $t0, $t0, 4
2:  jal   main
    nop
    # exit(v0) vía BIOS A0:06h
    move  $a0, $v0
    li    $t2, 0xA0
    jr    $t2
    li    $t1, 0x06
