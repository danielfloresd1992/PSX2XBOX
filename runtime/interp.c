/* Intérprete MIPS R3000A de respaldo.
 * Se usa para código que no se pudo recompilar de antemano: overlays cargados
 * desde el CD, código automodificable, saltos a direcciones desconocidas y
 * manejadores de excepción. Modela branch delay slots y load delay slots. */
#include "psxrt.h"

#define RS ((w >> 21) & 31)
#define RT ((w >> 16) & 31)
#define RD ((w >> 11) & 31)
#define SA ((w >> 6) & 31)
#define IMM ((uint32_t)(int32_t)(int16_t)(w & 0xFFFF))
#define UIMM (w & 0xFFFF)

void interp_run(uint32_t pc, uint32_t stop) {
    uint32_t npc = pc + 4;
    uint32_t ld_reg = 0, ld_val = 0;      /* carga pendiente (load delay) */
    int jumped = 1, was_call = 0;         /* ¿llegamos a pc por un salto? */
    uint32_t link = 0;
    int branch_pending = 0, next_is_call = 0, cop0_irq_check = 0;
    uint32_t pending_link = 0;

    for (;;) {
        if (jumped) {
            jumped = 0;
            if (pc == stop) {
                if (ld_reg) { R(ld_reg) = ld_val; ld_reg = 0; }
                return;
            }
            if (bios_hle_enabled && (pc & 0x1FFFFFFF) == HLE_EXC_HANDLER) {
                /* el manejador del juego le pasa la excepción a la BIOS: al
                 * terminar vuelve directamente al punto de la excepción */
                if (ld_reg) { R(ld_reg) = ld_val; ld_reg = 0; }
                bios_hle_exception();
                pc = cpu.cop0[14];   /* solo si no había una excepción en curso */
                npc = pc + 4;
                was_call = 0;
                jumped = 1;
                continue;
            }
            if (bios_hle_enabled && bios_hle_is_vector(pc)) {
                if (ld_reg) { R(ld_reg) = ld_val; ld_reg = 0; }
                bios_hle_call(pc & 0x1FFFFFFF, R(9));
                pc = was_call ? link : R(31);
                npc = pc + 4;
                was_call = 0;
                jumped = 1;
                continue;
            }
            uint32_t phys = pc & 0x1FFFFFFF;
            if (phys < 0x800000) {
                psx_fn f = psx_fn_lut[(phys & 0x1FFFFF) >> 2];
                if (f) {
                    if (ld_reg) { R(ld_reg) = ld_val; ld_reg = 0; }
                    f();
                    pc = was_call ? link : R(31);
                    npc = pc + 4;
                    was_call = 0;
                    jumped = 1;
                    continue;
                }
            }
            was_call = 0;
        }

        uint32_t cur = pc;
        uint32_t w = RD32(cur);
        pc = npc;
        npc += 4;
        CYC(1);

        uint32_t new_ld_reg = 0, new_ld_val = 0;
        uint32_t wr_reg = 0, wr_val = 0;     /* escritura normal de esta instrucción */
        int this_is_branch = 0;
        uint32_t op = w >> 26;

#define SET(r, v) do { wr_reg = (r); wr_val = (v); } while (0)
#define LOAD(r, v) do { new_ld_reg = (r); new_ld_val = (v); } while (0)
#define BRANCH(cond, tgt) do { this_is_branch = 1; if (cond) { npc = (tgt); branch_pending = 1; } } while (0)

        switch (op) {
        case 0x00: {
            uint32_t fn = w & 0x3F;
            switch (fn) {
            case 0x00: SET(RD, R(RT) << SA); break;
            case 0x02: SET(RD, R(RT) >> SA); break;
            case 0x03: SET(RD, (uint32_t)((int32_t)R(RT) >> SA)); break;
            case 0x04: SET(RD, R(RT) << (R(RS) & 31)); break;
            case 0x06: SET(RD, R(RT) >> (R(RS) & 31)); break;
            case 0x07: SET(RD, (uint32_t)((int32_t)R(RT) >> (R(RS) & 31))); break;
            case 0x08: this_is_branch = 1; npc = R(RS); branch_pending = 1; break;            /* jr */
            case 0x09: this_is_branch = 1; npc = R(RS); SET(RD, cur + 8);                    /* jalr */
                       branch_pending = 1; next_is_call = 1; pending_link = cur + 8; break;
            case 0x0C:
                if (ld_reg) { R(ld_reg) = ld_val; ld_reg = 0; }
                psx_syscall(cur); break;
            case 0x0D: psx_break(cur); break;
            case 0x10: SET(RD, cpu.hi); break;
            case 0x11: cpu.hi = R(RS); break;
            case 0x12: SET(RD, cpu.lo); break;
            case 0x13: cpu.lo = R(RS); break;
            case 0x18: psx_mult(R(RS), R(RT)); break;
            case 0x19: psx_multu(R(RS), R(RT)); break;
            case 0x1A: psx_div(R(RS), R(RT)); break;
            case 0x1B: psx_divu(R(RS), R(RT)); break;
            case 0x20: case 0x21: SET(RD, R(RS) + R(RT)); break;
            case 0x22: case 0x23: SET(RD, R(RS) - R(RT)); break;
            case 0x24: SET(RD, R(RS) & R(RT)); break;
            case 0x25: SET(RD, R(RS) | R(RT)); break;
            case 0x26: SET(RD, R(RS) ^ R(RT)); break;
            case 0x27: SET(RD, ~(R(RS) | R(RT))); break;
            case 0x2A: SET(RD, (int32_t)R(RS) < (int32_t)R(RT)); break;
            case 0x2B: SET(RD, R(RS) < R(RT)); break;
            default: psx_invalid(cur, w); return;
            }
            break;
        }
        case 0x01: {
            int ge = (RT & 1), lnk = (RT & 0x1E) == 0x10;
            int cond = ge ? ((int32_t)R(RS) >= 0) : ((int32_t)R(RS) < 0);
            uint32_t tgt = cur + 4 + (IMM << 2);
            if (lnk) { SET(31, cur + 8); }
            BRANCH(cond, tgt);
            if (cond && lnk) { next_is_call = 1; pending_link = cur + 8; }
            break;
        }
        case 0x02: this_is_branch = 1; npc = (pc & 0xF0000000u) | ((w & 0x03FFFFFF) << 2); branch_pending = 1; break;
        case 0x03: this_is_branch = 1; npc = (pc & 0xF0000000u) | ((w & 0x03FFFFFF) << 2);
                   SET(31, cur + 8); branch_pending = 1; next_is_call = 1; pending_link = cur + 8; break;
        case 0x04: BRANCH(R(RS) == R(RT), cur + 4 + (IMM << 2)); break;
        case 0x05: BRANCH(R(RS) != R(RT), cur + 4 + (IMM << 2)); break;
        case 0x06: BRANCH((int32_t)R(RS) <= 0, cur + 4 + (IMM << 2)); break;
        case 0x07: BRANCH((int32_t)R(RS) > 0, cur + 4 + (IMM << 2)); break;
        case 0x08: case 0x09: SET(RT, R(RS) + IMM); break;
        case 0x0A: SET(RT, (int32_t)R(RS) < (int32_t)IMM); break;
        case 0x0B: SET(RT, R(RS) < IMM); break;
        case 0x0C: SET(RT, R(RS) & UIMM); break;
        case 0x0D: SET(RT, R(RS) | UIMM); break;
        case 0x0E: SET(RT, R(RS) ^ UIMM); break;
        case 0x0F: SET(RT, UIMM << 16); break;
        case 0x10: {  /* COP0 */
            uint32_t rs = RS;
            if (rs == 0) LOAD(RT, psx_mfc0(RD));
            else if (rs == 4) { psx_mtc0(RD, R(RT)); if (RD == 12 || RD == 13) cop0_irq_check = 1; }
            else if (rs == 0x10 && (w & 0x3F) == 0x10) psx_rfe();
            else { psx_invalid(cur, w); return; }
            break;
        }
        case 0x12: {  /* COP2 (GTE) */
            uint32_t rs = RS;
            if (rs & 0x10) gte_command(w & 0x1FFFFFF);
            else if (rs == 0) LOAD(RT, gte_read_data(RD));
            else if (rs == 2) LOAD(RT, gte_read_ctrl(RD));
            else if (rs == 4) gte_write_data(RD, R(RT));
            else if (rs == 6) gte_write_ctrl(RD, R(RT));
            else { psx_invalid(cur, w); return; }
            break;
        }
        case 0x20: LOAD(RT, (uint32_t)(int32_t)(int8_t)RD8(R(RS) + IMM)); break;
        case 0x21: LOAD(RT, (uint32_t)(int32_t)(int16_t)RD16(R(RS) + IMM)); break;
        case 0x22: { uint32_t old = (ld_reg == RT) ? ld_val : R(RT); LOAD(RT, psx_lwl(old, R(RS) + IMM)); break; }
        case 0x23: LOAD(RT, RD32(R(RS) + IMM)); break;
        case 0x24: LOAD(RT, RD8(R(RS) + IMM)); break;
        case 0x25: LOAD(RT, RD16(R(RS) + IMM)); break;
        case 0x26: { uint32_t old = (ld_reg == RT) ? ld_val : R(RT); LOAD(RT, psx_lwr(old, R(RS) + IMM)); break; }
        case 0x28: WR8(R(RS) + IMM, R(RT)); break;
        case 0x29: WR16(R(RS) + IMM, R(RT)); break;
        case 0x2A: psx_swl(R(RS) + IMM, R(RT)); break;
        case 0x2B: WR32(R(RS) + IMM, R(RT)); break;
        case 0x2E: psx_swr(R(RS) + IMM, R(RT)); break;
        case 0x32: gte_write_data(RT, RD32(R(RS) + IMM)); break;
        case 0x3A: WR32(R(RS) + IMM, gte_read_data(RT)); break;
        default: psx_invalid(cur, w); return;
        }

        /* aplicar la carga pendiente de la instrucción anterior (si no se pisó) */
        if (ld_reg && ld_reg != wr_reg) R(ld_reg) = ld_val;
        if (wr_reg) R(wr_reg) = wr_val;
        ld_reg = new_ld_reg; ld_val = new_ld_val;
        if (ld_reg == 0) ld_val = 0;
        R(0) = 0;

        if (this_is_branch) continue;      /* el delay slot se ejecuta a continuación */
        if (cop0_irq_check && !branch_pending) {
            /* tras cambiar SR o CAUSE una IRQ pendiente entra enseguida (antes de la siguiente instrucción) */
            cop0_irq_check = 0;
            CHECK_EVENTS(pc);
        }
        if (branch_pending) {
            /* terminó el delay slot: el control se transfiere a pc */
            branch_pending = 0;
            jumped = 1;
            was_call = next_is_call; link = pending_link;
            next_is_call = 0;
            CHECK_EVENTS(pc);
        }
    }
}
