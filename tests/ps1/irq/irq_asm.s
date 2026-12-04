# Igual que startIntr de libetc (PsyQ): setjmp, pila propia en el búfer y
# HookEntryInt. En cada IRQ el kernel "vuelve" del setjmp con v0 = 1, a mitad
# de esta función, y desde ahí se llama a trap_intr.
.set noreorder
.global start_intr
start_intr:
    addiu $sp, $sp, -24
    sw    $ra, 20($sp)
    la    $a0, intr_buf
    li    $t2, 0xA0
    jalr  $t2                   # setjmp(intr_buf) = A:13h
    li    $t1, 0x13
    bnez  $v0, 1f               # v0 = 1: llegamos por la salida personalizada
    nop
    la    $a0, intr_buf
    la    $t0, intr_stack + 1016
    sw    $t0, 4($a0)           # sp del búfer = pila propia
    li    $t2, 0xB0
    jalr  $t2                   # HookEntryInt(intr_buf) = B:19h
    li    $t1, 0x19
    lw    $ra, 20($sp)
    nop                         # load delay: jr necesita el ra ya cargado
    jr    $ra
    addiu $sp, $sp, 24
1:  jal   trap_intr             # no vuelve: termina con ReturnFromException
    nop
2:  b     2b
    nop

# Manejador propio en 0x80 (como hacen algunos juegos): cuenta la excepción y
# se la pasa a la BIOS saltando a la copia de las instrucciones originales.
.global my_handler
my_handler:
    la    $k1, my_count
    lw    $k0, 0($k1)
    nop
    addiu $k0, $k0, 1
    sw    $k0, 0($k1)
    la    $k0, orig_vec
    jr    $k0
    nop
