# Casos que dependen del hardware MIPS R3000A (no reproducibles en C)
.set noreorder
.global asm_test
# Escribe resultados en el arreglo apuntado por a0
asm_test:
    # 1) load delay slot: la instrucción siguiente ve el valor viejo
    li    $t0, 1
    li    $t1, 5
    sw    $t1, 0($a0)
    lw    $t0, 0($a0)
    addu  $t2, $t0, $zero      # t2 = 1 (valor viejo)
    addu  $t3, $t0, $zero      # t3 = 5 (valor nuevo)
    sw    $t2, 4($a0)
    sw    $t3, 8($a0)
    # 2) división por cero con signo (positivo): lo=-1, hi=n
    li    $t0, 1234
    div   $zero, $t0, $zero
    mflo  $t1
    mfhi  $t2
    sw    $t1, 12($a0)
    sw    $t2, 16($a0)
    # 3) división por cero con signo (negativo): lo=1, hi=n
    li    $t0, -77
    div   $zero, $t0, $zero
    mflo  $t1
    mfhi  $t2
    sw    $t1, 20($a0)
    sw    $t2, 24($a0)
    # 4) 0x80000000 / -1: lo=0x80000000, hi=0
    lui   $t0, 0x8000
    li    $t1, -1
    div   $zero, $t0, $t1
    mflo  $t2
    mfhi  $t3
    sw    $t2, 28($a0)
    sw    $t3, 32($a0)
    # 5) divu por cero: lo=0xFFFFFFFF, hi=n
    li    $t0, 99
    divu  $zero, $t0, $zero
    mflo  $t1
    mfhi  $t2
    sw    $t1, 36($a0)
    sw    $t2, 40($a0)
    # 6) instrucción en el delay slot de un salto tomado
    li    $t0, 0
    beq   $zero, $zero, 1f
    addiu $t0, $t0, 10          # se ejecuta
    addiu $t0, $t0, 100         # se salta
1:  sw    $t0, 44($a0)
    # 7) lwl/lwr desalineado (lee 4 bytes desde a0+1)
    lwl   $t1, 4($a0)
    lwr   $t1, 1($a0)
    nop                         # load delay de lwr
    sw    $t1, 48($a0)
    # 8) jalr y retorno, con delay slot
    move  $t8, $ra              # guardar ra (jalr lo pisa)
    la    $t9, sub1
    jalr  $t9
    li    $v0, 3                # delay slot: v0=3 antes de entrar
    sw    $v0, 52($a0)
    # 9-10) tabla de saltos con la base en un registro s cargado en el prólogo,
    # y una llamada antes del jr (ra ya apunta dentro de la función). La
    # función debe volver con el resultado y con sp y s0 intactos.
    addiu $sp, $sp, -8
    sw    $s0, 0($sp)
    li    $s0, 0x5A5A
    move  $t7, $sp
    jal   jt_func
    li    $a1, 2                # delay slot: índice 2 -> 30
    sw    $v0, 56($a0)          # caso 9: 30
    subu  $t6, $sp, $t7         # 0 si sp volvió bien
    xori  $t5, $s0, 0x5A5A      # 0 si s0 volvió bien
    or    $t6, $t6, $t5
    sw    $t6, 60($a0)          # caso 10: 0
    # 11-12) jr a un destino calculado dentro de la función (ver jt2_func)
    li    $s0, 0x5A5A
    jal   jt2_func
    nop
    sw    $v0, 64($a0)          # caso 11: 3 vueltas
    subu  $t6, $sp, $t7
    xori  $t5, $s0, 0x5A5A
    or    $t6, $t6, $t5
    sw    $t6, 68($a0)          # caso 12: 0
    lw    $s0, 0($sp)
    addiu $sp, $sp, 8
    move  $ra, $t8
    jr    $ra
    nop
sub1:
    jr    $ra
    addiu $v0, $v0, 4           # v0 = 7

jt_func:
    addiu $sp, $sp, -24
    sw    $ra, 16($sp)
    sw    $s0, 20($sp)
    lui   $v0, %hi(jt_tabla)
    addiu $s0, $v0, %lo(jt_tabla)   # base de la tabla, lejos del jr
    jal   jt_hoja
    nop
    sltiu $v0, $a1, 3
    beqz  $v0, jt_fuera
    sll   $v0, $a1, 2
    addu  $v0, $v0, $s0
    lw    $v0, 0($v0)
    nop
    jr    $v0
    nop
jt_c0:
    b     jt_fin
    li    $v0, 10
jt_c1:
    b     jt_fin
    li    $v0, 20
jt_c2:
    b     jt_fin
    li    $v0, 30
jt_fuera:
    li    $v0, -1
jt_fin:
    lw    $ra, 16($sp)
    lw    $s0, 20($sp)
    jr    $ra
    addiu $sp, $sp, 24
jt_hoja:
    jr    $ra
    li    $v1, 0x1234

# Bucle que vuelve atrás con un jr a una dirección calculada (sin etiqueta ni
# tabla): el código recompilado tiene que seguir en el intérprete hasta el
# retorno real de la función, no hasta el ra de la llamada interna (que se
# vuelve a alcanzar en la siguiente vuelta del bucle).
jt2_func:
    addiu $sp, $sp, -24
    sw    $ra, 16($sp)
    sw    $s0, 20($sp)
    li    $s0, 0
jt2_bucle:
    jal   jt_hoja
    addiu $s0, $s0, 1           # delay slot: s0 = vueltas
    sltiu $t1, $s0, 3           # jt_hoja vuelve aquí
    beqz  $t1, jt2_fin
    addiu $t0, $ra, -8          # delay slot: t0 = jt2_bucle, calculado
    jr    $t0
    nop
jt2_fin:
    move  $v0, $s0
    lw    $ra, 16($sp)
    lw    $s0, 20($sp)
    jr    $ra
    addiu $sp, $sp, 24

.data
jt_tabla:
    .word jt_c0, jt_c1, jt_c2
