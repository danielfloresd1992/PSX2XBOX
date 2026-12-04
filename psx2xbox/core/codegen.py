"""Generador de C: convierte las funciones MIPS analizadas en código C compilable.

Cada función MIPS se convierte en una función C `void f_XXXXXXXX(void)`.
Los registros viven en la estructura global `cpu` del runtime (macro R(n)).
Los saltos dentro de la función son `goto`; las llamadas son llamadas C.
"""
from __future__ import annotations
import os
from .analyzer import AnalysisResult, Function
from .mips import Insn, FLOW_NONE, FLOW_BRANCH, FLOW_JUMP, FLOW_CALL, FLOW_JR, FLOW_JALR

FUNCS_PER_FILE = 150


def fname(addr: int) -> str:
    return f"f_{addr:08X}"


def lbl(addr: int) -> str:
    return f"L_{addr:08X}"


def h32(v: int) -> str:
    return f"0x{v & 0xFFFFFFFF:08X}u"


class FunctionEmitter:
    def __init__(self, func: Function, all_entries: set[int]):
        self.f = func
        self.entries = all_entries
        self.out: list[str] = []
        self.tmp = 0

    # ----------------------------------------------------------- utilidades
    def w(self, line: str, ind: int = 1):
        self.out.append("    " * ind + line)

    def call_expr(self, target: int) -> str:
        if target in self.entries:
            return f"CALLF({fname(target)}, {h32(target)});"
        return f"psx_call({h32(target)});"

    def jump_expr(self, target: int) -> str:
        """Salto sin retorno fuera del código conocido de la función: a otra
        función recompilada (salto de cola) o, si no, al intérprete, que sigue
        hasta que esta función vuelva a su llamador (ra0 = R(31) de entrada)."""
        if target in self.entries:
            return f"CALLF({fname(target)}, {h32(target)});"
        return f"psx_jump({h32(target)}, ra0);"

    def goto_or_tail(self, target: int, ind: int) -> None:
        if target in self.f.labels and target in self.f.insns:
            self.w(f"CHECK_EVENTS({h32(target)}); goto {lbl(target)};", ind)
        else:
            self.w(f"CHECK_EVENTS({h32(target)}); {self.jump_expr(target)} return;", ind)

    # --------------------------------------------- instrucción simple a C
    def simple(self, i: Insn, ld_var: str | None = None) -> list[str]:
        """Devuelve las sentencias C de una instrucción sin control de flujo.
        Si `ld_var` no es None, el resultado de una carga se deja en esa variable
        (para modelar el load delay slot) en vez de escribir el registro."""
        n, rs, rt, rd = i.name, i.rs, i.rt, i.rd
        R = lambda r: f"R({r})"
        imm, uimm = i.imm, i.uimm
        addr = f"R({rs}) + {imm}" if imm else f"R({rs})"

        def wr(reg: int, expr: str) -> list[str]:
            if reg == 0:
                return [f"(void)({expr});"] if "RD" in expr or "gte_" in expr or "cpu.cop0" in expr else []
            if ld_var is not None and reg == i.delayed_write:
                return [f"{ld_var} = {expr};"]
            return [f"R({reg}) = {expr};"]

        if i.word == 0:
            return []
        if n == "sll": return wr(rd, f"{R(rt)} << {i.sa}")
        if n == "srl": return wr(rd, f"{R(rt)} >> {i.sa}")
        if n == "sra": return wr(rd, f"(uint32_t)((int32_t){R(rt)} >> {i.sa})")
        if n == "sllv": return wr(rd, f"{R(rt)} << ({R(rs)} & 31)")
        if n == "srlv": return wr(rd, f"{R(rt)} >> ({R(rs)} & 31)")
        if n == "srav": return wr(rd, f"(uint32_t)((int32_t){R(rt)} >> ({R(rs)} & 31))")
        if n in ("add", "addu"): return wr(rd, f"{R(rs)} + {R(rt)}")
        if n in ("sub", "subu"): return wr(rd, f"{R(rs)} - {R(rt)}")
        if n == "and": return wr(rd, f"{R(rs)} & {R(rt)}")
        if n == "or": return wr(rd, f"{R(rs)} | {R(rt)}")
        if n == "xor": return wr(rd, f"{R(rs)} ^ {R(rt)}")
        if n == "nor": return wr(rd, f"~({R(rs)} | {R(rt)})")
        if n == "slt": return wr(rd, f"(int32_t){R(rs)} < (int32_t){R(rt)}")
        if n == "sltu": return wr(rd, f"{R(rs)} < {R(rt)}")
        if n == "mfhi": return wr(rd, "cpu.hi")
        if n == "mflo": return wr(rd, "cpu.lo")
        if n == "mthi": return [f"cpu.hi = {R(rs)};"]
        if n == "mtlo": return [f"cpu.lo = {R(rs)};"]
        if n == "mult": return [f"psx_mult({R(rs)}, {R(rt)});"]
        if n == "multu": return [f"psx_multu({R(rs)}, {R(rt)});"]
        if n == "div": return [f"psx_div({R(rs)}, {R(rt)});"]
        if n == "divu": return [f"psx_divu({R(rs)}, {R(rt)});"]
        if n in ("addi", "addiu"): return wr(rt, f"{R(rs)} + {h32(imm)}" if imm else R(rs))
        if n == "slti": return wr(rt, f"(int32_t){R(rs)} < {imm}")
        if n == "sltiu": return wr(rt, f"{R(rs)} < {h32(imm)}")
        if n == "andi": return wr(rt, f"{R(rs)} & 0x{uimm:X}u")
        if n == "ori": return wr(rt, f"{R(rs)} | 0x{uimm:X}u" if uimm else R(rs))
        if n == "xori": return wr(rt, f"{R(rs)} ^ 0x{uimm:X}u")
        if n == "lui": return wr(rt, h32(uimm << 16))
        if n == "lb": return wr(rt, f"(uint32_t)(int32_t)(int8_t)RD8({addr})")
        if n == "lbu": return wr(rt, f"RD8({addr})")
        if n == "lh": return wr(rt, f"(uint32_t)(int32_t)(int16_t)RD16({addr})")
        if n == "lhu": return wr(rt, f"RD16({addr})")
        if n == "lw": return wr(rt, f"RD32({addr})")
        if n == "lwl": return wr(rt, f"psx_lwl({R(rt)}, {addr})")
        if n == "lwr": return wr(rt, f"psx_lwr({R(rt)}, {addr})")
        if n == "sb": return [f"WR8({addr}, {R(rt)});"]
        if n == "sh": return [f"WR16({addr}, {R(rt)});"]
        if n == "sw": return [f"WR32({addr}, {R(rt)});"]
        if n == "swl": return [f"psx_swl({addr}, {R(rt)});"]
        if n == "swr": return [f"psx_swr({addr}, {R(rt)});"]
        if n == "mfc0": return wr(rt, f"psx_mfc0({rd})")
        if n == "mtc0": return [f"psx_mtc0({rd}, {R(rt)});"]
        if n == "rfe": return ["psx_rfe();"]
        if n == "mfc2": return wr(rt, f"gte_read_data({rd})")
        if n == "cfc2": return wr(rt, f"gte_read_ctrl({rd})")
        if n == "mtc2": return [f"gte_write_data({rd}, {R(rt)});"]
        if n == "ctc2": return [f"gte_write_ctrl({rd}, {R(rt)});"]
        if n == "lwc2": return [f"gte_write_data({rt}, RD32({addr}));"]
        if n == "swc2": return [f"WR32({addr}, gte_read_data({rt}));"]
        if n == "cop2": return [f"gte_command(0x{i.word & 0x1FFFFFF:07X});"]
        if n == "syscall": return [f"psx_syscall({h32(i.addr)});"]
        if n == "break": return [f"psx_break({h32(i.addr)});"]
        return [f"psx_invalid({h32(i.addr)}, {h32(i.word)}); return;"]

    def comment(self, i: Insn) -> str:
        return f"/* {i.addr:08X}: {i.text()} */"

    # ------------------------------------------------------- unidad de salto
    def emit_branch_unit(self, i: Insn, ds: Insn | None, pend: tuple | None):
        """Emite un salto con su delay slot. `pend` = (reg, var) de una carga
        pendiente (load delay) que debe aplicarse después de leer los operandos."""
        ind = 1
        self.w("{", ind)
        ind = 2
        n = i.name
        cond = None
        if i.flow == FLOW_BRANCH:
            rs, rt = f"R({i.rs})", f"R({i.rt})"
            if n == "beq": cond = f"{rs} == {rt}" if i.rs != i.rt else "1"
            elif n == "bne": cond = f"{rs} != {rt}"
            elif n == "blez": cond = f"(int32_t){rs} <= 0"
            elif n == "bgtz": cond = f"(int32_t){rs} > 0"
            elif n.startswith("bltz"): cond = f"(int32_t){rs} < 0"
            elif n.startswith("bgez"): cond = f"(int32_t){rs} >= 0"
            self.w(f"int c = {cond};", ind)
        elif i.flow in (FLOW_JR, FLOW_JALR):
            self.w(f"uint32_t t = R({i.rs});", ind)
        if pend is not None:
            reg, var = pend
            if reg not in i.writes:
                self.w(f"R({reg}) = {var};", ind)
        if i.flow == FLOW_CALL or (i.flow == FLOW_BRANCH and n.endswith("al")):
            self.w(f"R(31) = {h32(i.addr + 8)};", ind)
        if i.flow == FLOW_JALR and i.rd != 0:
            self.w(f"R({i.rd}) = {h32(i.addr + 8)};", ind)
        # delay slot
        if ds is not None:
            self.w(self.comment(ds), ind)
            if ds.is_branchlike:
                self.w(f"/* salto dentro de un delay slot: no soportado */", ind)
            else:
                for s in self.simple(ds):
                    self.w(s, ind)
        nxt = i.addr + 8
        if i.flow == FLOW_BRANCH:
            if n.endswith("al"):
                self.w(f"if (c) {{ {self.call_expr(i.target)} }}", ind)
            elif cond == "1":
                self.goto_or_tail(i.target, ind)
            else:
                self.w("if (c) {", ind)
                self.goto_or_tail(i.target, ind + 1)
                self.w("}", ind)
        elif i.flow == FLOW_JUMP:
            self.goto_or_tail(i.target, ind)
        elif i.flow == FLOW_CALL:
            self.w(self.call_expr(i.target), ind)
        elif i.flow == FLOW_JALR:
            self.w("psx_call(t);", ind)
        elif i.flow == FLOW_JR:
            if i.rs == 31:
                self.w("return;", ind)
            else:
                targets = self.f.jump_tables.get(i.addr)
                cases = sorted(set(targets)) if targets else sorted(a for a in self.f.labels if a in self.f.insns)
                kind = "tabla de saltos" if targets else "salto indirecto"
                self.w(f"CHECK_EVENTS(t); /* {kind} */", ind)
                self.w("switch (t) {", ind)
                for a in cases:
                    if a in self.f.insns:
                        self.w(f"case {h32(a)}: goto {lbl(a)};", ind + 1)
                # destino desconocido: puede ser código de esta misma función que
                # el análisis no encontró, así que no basta con psx_call(t)
                self.w("default: psx_jump(t, ra0); return;", ind + 1)
                self.w("}", ind)
        self.w("}", 1)
        # ¿puede continuar a la siguiente instrucción?
        falls = i.flow in (FLOW_CALL, FLOW_JALR) or (i.flow == FLOW_BRANCH and cond != "1")
        return falls, nxt

    # ------------------------------------------------------------ función
    def emit(self) -> str:
        f = self.f
        insns = f.insns
        addrs = sorted(insns)
        # direcciones que son delay slots (se emiten junto a su salto)
        delay_slots = {a + 4 for a in addrs if insns[a].is_branchlike and (a + 4) in insns}
        self.w(f"/* función {f.entry:08X} ({len(addrs)} instrucciones) */", 0)
        self.w(f"void {fname(f.entry)}(void)", 0)
        self.w("{", 0)
        # dirección de retorno al llamador, para los saltos que acaban en el intérprete
        self.w("const uint32_t ra0 = R(31); (void)ra0;", 1)
        # la entrada puede no ser la primera dirección (código antes de la entrada)
        if addrs and addrs[0] != f.entry:
            self.w(f"goto {lbl(f.entry)};", 1)
        idx = 0
        expected_next = None  # dirección a la que cae el flujo
        seg_start = True
        while idx < len(addrs):
            a = addrs[idx]
            i = insns[a]
            if a in delay_slots and a not in f.labels:
                idx += 1
                continue
            if expected_next is not None and expected_next != a:
                # hueco: el flujo debía continuar en otra dirección
                if expected_next in insns:
                    self.w(f"goto {lbl(expected_next)};", 1)
                else:
                    self.w(f"{self.jump_expr(expected_next)} return;", 1)
            if a in f.labels or a == f.entry or expected_next != a:
                self.w(f"{lbl(a)}:", 0)
                seg_start = True
            if seg_start:
                # contar instrucciones del segmento para el reloj de ciclos
                k, j = 0, idx
                while j < len(addrs):
                    ins = insns[addrs[j]]
                    k += 1
                    if ins.is_branchlike:
                        k += 1
                        break
                    if j + 1 < len(addrs) and (addrs[j + 1] in f.labels or addrs[j + 1] != addrs[j] + 4):
                        break
                    j += 1
                self.w(f"CYC({k});", 1)
                seg_start = False
            if a in delay_slots:
                # delay slot que además es destino de salto: se emite suelto
                self.w(self.comment(i), 1)
                for s in self.simple(i):
                    self.w(s, 1)
                expected_next = a + 4
                idx += 1
                continue

            if i.is_branchlike:
                ds = insns.get(a + 4)
                self.w(self.comment(i), 1)
                falls, nxt = self.emit_branch_unit(i, ds, None)
                expected_next = nxt if falls else None
                seg_start = True
                idx += 1
                continue

            if not i.valid:
                self.w(self.comment(i), 1)
                self.w(f"psx_invalid({h32(a)}, {h32(i.word)}); return;", 1)
                expected_next = None
                idx += 1
                continue

            # ---- load delay slot: la siguiente instrucción lee el registro cargado
            nxt_i = insns.get(a + 4)
            dw = i.delayed_write
            if (dw and nxt_i is not None and (a + 4) not in f.labels and dw in nxt_i.reads
                    and not (nxt_i.name in ("lwl", "lwr") and nxt_i.rt == dw and i.name in ("lwl", "lwr"))
                    and nxt_i.valid):
                self.w(self.comment(i) + " /* load delay */", 1)
                self.w("{", 1)
                self.w("uint32_t ld;", 2)
                for s in self.simple(i, ld_var="ld"):
                    self.w(s, 2)
                if nxt_i.is_branchlike:
                    self.w(self.comment(nxt_i), 2)
                    ds = insns.get(a + 8)
                    self.out.append("    " * 2 + "/* el salto usa el valor anterior del registro */")
                    # emitir el salto dentro del bloque con la carga pendiente
                    sub = FunctionEmitter(f, self.entries)
                    falls, nxt = sub.emit_branch_unit(nxt_i, ds, (dw, "ld"))
                    for line in sub.out:
                        self.out.append("    " + line)
                    self.w("}", 1)
                    expected_next = nxt if falls else None
                    seg_start = True
                    idx += 1
                    # saltar el branch (ya emitido); su delay slot se omite por estar en delay_slots
                    while idx < len(addrs) and addrs[idx] <= a + 4:
                        idx += 1
                    continue
                self.w(self.comment(nxt_i), 2)
                for s in self.simple(nxt_i):
                    self.w(s, 2)
                if dw not in nxt_i.writes:
                    self.w(f"R({dw}) = ld;", 2)
                self.w("}", 1)
                expected_next = a + 8
                idx += 1
                while idx < len(addrs) and addrs[idx] <= a + 4:
                    idx += 1
                continue

            self.w(self.comment(i), 1)
            for s in self.simple(i):
                self.w(s, 1)
            if i.name == "mtc0" and i.rd in (12, 13):
                # al cambiar SR o CAUSE, una IRQ pendiente entra antes de la siguiente instrucción
                self.w(f"CHECK_EVENTS({h32(a + 4)});", 1)
            expected_next = a + 4
            idx += 1
        if expected_next is not None:
            if expected_next in insns:
                self.w(f"goto {lbl(expected_next)};", 1)
            else:
                self.w(f"{self.jump_expr(expected_next)} return;", 1)
        self.w("}", 0)
        return "\n".join(self.out) + "\n"


def generate(result: AnalysisResult, outdir: str, game_id: str, log=print) -> dict:
    """Escribe los .c generados en `outdir`. Devuelve un resumen."""
    os.makedirs(outdir, exist_ok=True)
    exe = result.exe
    entries = set(result.functions)
    funcs = [result.functions[e] for e in sorted(entries)]
    files = []
    header = (
        "/* Código generado automáticamente por PSX2XBOX — no editar a mano. */\n"
        '#include "psxrt.h"\n#include "recomp_funcs.h"\n\n'
    )
    # declaraciones
    with open(os.path.join(outdir, "recomp_funcs.h"), "w") as fh:
        fh.write("/* Declaraciones de las funciones recompiladas */\n#pragma once\n")
        for f in funcs:
            fh.write(f"void {fname(f.entry)}(void);\n")
    for n in range(0, len(funcs), FUNCS_PER_FILE):
        chunk = funcs[n:n + FUNCS_PER_FILE]
        path = os.path.join(outdir, f"recomp_{n // FUNCS_PER_FILE:03d}.c")
        with open(path, "w") as fh:
            fh.write(header)
            for f in chunk:
                fh.write(FunctionEmitter(f, entries).emit())
                fh.write("\n")
        files.append(path)
    # tabla de funciones + imagen del ejecutable
    with open(os.path.join(outdir, "recomp_table.c"), "w") as fh:
        fh.write(header)
        fh.write("const psx_func_entry psx_func_table[] = {\n")
        for f in funcs:
            fh.write(f"    {{ {h32(f.entry)}, {h32(f.start)}, {h32(f.end)}, {fname(f.entry)} }},\n")
        fh.write("};\n")
        fh.write(f"const int psx_func_count = {len(funcs)};\n")
    with open(os.path.join(outdir, "game_image.c"), "w") as fh:
        fh.write('/* Imagen del ejecutable original (se copia a la RAM emulada al arrancar) */\n#include "psxrt.h"\n')
        fh.write(f'const char psx_game_id[] = "{game_id}";\n')
        fh.write(f"const psx_exe_info psx_exe = {{ {h32(exe.pc)}, {h32(exe.gp)}, {h32(exe.text_addr)}, "
                 f"{len(exe.body)}u, {h32(exe.bss_addr)}, {exe.bss_size}u, {h32(exe.initial_sp)} }};\n")
        fh.write("const unsigned char psx_exe_body[] = {\n")
        body = exe.body
        for k in range(0, len(body), 24):
            fh.write("  " + ",".join(str(b) for b in body[k:k + 24]) + ",\n")
        fh.write("};\n")
    files += [os.path.join(outdir, "recomp_table.c"), os.path.join(outdir, "game_image.c")]
    log(f"  C generado: {len(funcs)} funciones en {len(files)} archivos")
    return {"files": files, "functions": len(funcs)}
