"""Decodificador y desensamblador del MIPS R3000A (CPU de PlayStation).

Cada instrucción de 32 bits se convierte en un objeto `Insn` con sus campos
ya extraídos y una clasificación que usan el analizador y el generador de C.
"""
from __future__ import annotations
from dataclasses import dataclass, field

REG_NAMES = [
    "zero", "at", "v0", "v1", "a0", "a1", "a2", "a3",
    "t0", "t1", "t2", "t3", "t4", "t5", "t6", "t7",
    "s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7",
    "t8", "t9", "k0", "k1", "gp", "sp", "fp", "ra",
]

# Tipos de control de flujo
FLOW_NONE = 0        # instrucción normal
FLOW_BRANCH = 1      # salto condicional relativo (beq, bne, bltz...)
FLOW_JUMP = 2        # j
FLOW_CALL = 3        # jal
FLOW_JR = 4          # jr (retorno o salto indirecto)
FLOW_JALR = 5        # jalr (llamada indirecta)

LOADS = {"lb", "lh", "lw", "lbu", "lhu", "lwl", "lwr"}
STORES = {"sb", "sh", "sw", "swl", "swr"}


@dataclass
class Insn:
    addr: int
    word: int
    name: str = "invalid"
    rs: int = 0
    rt: int = 0
    rd: int = 0
    sa: int = 0
    imm: int = 0          # inmediato con signo
    uimm: int = 0         # inmediato sin signo
    target: int = 0       # destino de salto (si aplica)
    flow: int = FLOW_NONE
    reads: set = field(default_factory=set)   # registros GPR leídos
    writes: set = field(default_factory=set)  # registros GPR escritos
    delayed_write: int = 0  # registro escrito con load delay (0 = ninguno)

    @property
    def is_branchlike(self) -> bool:
        return self.flow != FLOW_NONE

    @property
    def valid(self) -> bool:
        return self.name != "invalid"

    def text(self) -> str:
        return disasm(self)


def _s16(v: int) -> int:
    return v - 0x10000 if v & 0x8000 else v


SPECIAL = {
    0x00: "sll", 0x02: "srl", 0x03: "sra", 0x04: "sllv", 0x06: "srlv", 0x07: "srav",
    0x08: "jr", 0x09: "jalr", 0x0C: "syscall", 0x0D: "break",
    0x10: "mfhi", 0x11: "mthi", 0x12: "mflo", 0x13: "mtlo",
    0x18: "mult", 0x19: "multu", 0x1A: "div", 0x1B: "divu",
    0x20: "add", 0x21: "addu", 0x22: "sub", 0x23: "subu",
    0x24: "and", 0x25: "or", 0x26: "xor", 0x27: "nor", 0x2A: "slt", 0x2B: "sltu",
}
PRIMARY = {
    0x02: "j", 0x03: "jal", 0x04: "beq", 0x05: "bne", 0x06: "blez", 0x07: "bgtz",
    0x08: "addi", 0x09: "addiu", 0x0A: "slti", 0x0B: "sltiu",
    0x0C: "andi", 0x0D: "ori", 0x0E: "xori", 0x0F: "lui",
    0x20: "lb", 0x21: "lh", 0x22: "lwl", 0x23: "lw", 0x24: "lbu", 0x25: "lhu", 0x26: "lwr",
    0x28: "sb", 0x29: "sh", 0x2A: "swl", 0x2B: "sw", 0x2E: "swr",
    0x32: "lwc2", 0x3A: "swc2",
}


def decode(addr: int, word: int) -> Insn:
    """Decodifica una instrucción. Las no reconocidas quedan como 'invalid'."""
    i = Insn(addr=addr, word=word)
    op = word >> 26
    i.rs = (word >> 21) & 31
    i.rt = (word >> 16) & 31
    i.rd = (word >> 11) & 31
    i.sa = (word >> 6) & 31
    i.uimm = word & 0xFFFF
    i.imm = _s16(i.uimm)
    rs, rt, rd = i.rs, i.rt, i.rd

    if op == 0:
        fn = word & 0x3F
        name = SPECIAL.get(fn)
        if name is None:
            return i
        i.name = name
        if name in ("sll", "srl", "sra"):
            i.reads, i.writes = {rt}, {rd}
        elif name in ("sllv", "srlv", "srav"):
            i.reads, i.writes = {rs, rt}, {rd}
        elif name == "jr":
            i.reads, i.flow = {rs}, FLOW_JR
        elif name == "jalr":
            i.reads, i.writes, i.flow = {rs}, {rd}, FLOW_JALR
        elif name in ("mfhi", "mflo"):
            i.writes = {rd}
        elif name in ("mthi", "mtlo"):
            i.reads = {rs}
        elif name in ("mult", "multu", "div", "divu"):
            i.reads = {rs, rt}
        elif name in ("syscall", "break"):
            pass
        else:  # aritmética de 3 registros
            i.reads, i.writes = {rs, rt}, {rd}
    elif op == 1:
        # REGIMM: en el R3000 el bit 0 de rt decide bgez/bltz y
        # (rt & 0x1E) == 0x10 decide si enlaza en $ra.
        ge = rt & 1
        link = (rt & 0x1E) == 0x10
        i.name = ("bgez" if ge else "bltz") + ("al" if link else "")
        i.reads = {rs}
        if link:
            i.writes = {31}
        i.flow = FLOW_BRANCH
        i.target = (addr + 4 + (i.imm << 2)) & 0xFFFFFFFF
    elif op in (2, 3):
        i.name = PRIMARY[op]
        i.target = ((addr + 4) & 0xF0000000) | ((word & 0x03FFFFFF) << 2)
        if op == 2:
            i.flow = FLOW_JUMP
        else:
            i.flow, i.writes = FLOW_CALL, {31}
    elif op in (4, 5, 6, 7):
        i.name = PRIMARY[op]
        i.reads = {rs, rt} if op in (4, 5) else {rs}
        i.flow = FLOW_BRANCH
        i.target = (addr + 4 + (i.imm << 2)) & 0xFFFFFFFF
    elif 8 <= op <= 0x0F:
        i.name = PRIMARY[op]
        i.reads = set() if op == 0x0F else {rs}
        i.writes = {rt}
    elif op == 0x10:  # COP0
        if rs == 0:
            i.name, i.writes = "mfc0", {rt}
            i.delayed_write = rt
        elif rs == 4:
            i.name, i.reads = "mtc0", {rt}
        elif rs == 0x10 and (word & 0x3F) == 0x10:
            i.name = "rfe"
        else:
            return i
    elif op == 0x12:  # COP2 (GTE)
        if rs & 0x10:
            i.name = "cop2"
        elif rs == 0:
            i.name, i.writes, i.delayed_write = "mfc2", {rt}, rt
        elif rs == 2:
            i.name, i.writes, i.delayed_write = "cfc2", {rt}, rt
        elif rs == 4:
            i.name, i.reads = "mtc2", {rt}
        elif rs == 6:
            i.name, i.reads = "ctc2", {rt}
        else:
            return i
    elif op in PRIMARY:
        i.name = PRIMARY[op]
        if i.name in LOADS:
            i.reads = {rs, rt} if i.name in ("lwl", "lwr") else {rs}
            i.writes = {rt}
            i.delayed_write = rt
        elif i.name in STORES:
            i.reads = {rs, rt}
        else:  # lwc2 / swc2
            i.reads = {rs}
    else:
        return i

    # $zero nunca se escribe realmente
    i.writes.discard(0)
    if i.delayed_write == 0:
        i.delayed_write = 0
    return i


def disasm(i: Insn) -> str:
    """Texto legible de la instrucción (se usa como comentario en el C)."""
    n = i.name
    r = REG_NAMES
    if n == "invalid":
        return f".word 0x{i.word:08X}"
    if i.word == 0:
        return "nop"
    if n in ("sll", "srl", "sra"):
        return f"{n} {r[i.rd]}, {r[i.rt]}, {i.sa}"
    if n in ("sllv", "srlv", "srav"):
        return f"{n} {r[i.rd]}, {r[i.rt]}, {r[i.rs]}"
    if n == "jr":
        return f"jr {r[i.rs]}"
    if n == "jalr":
        return f"jalr {r[i.rd]}, {r[i.rs]}"
    if n in ("mfhi", "mflo"):
        return f"{n} {r[i.rd]}"
    if n in ("mthi", "mtlo"):
        return f"{n} {r[i.rs]}"
    if n in ("mult", "multu", "div", "divu"):
        return f"{n} {r[i.rs]}, {r[i.rt]}"
    if n in ("syscall", "break", "rfe"):
        return n
    if n in SPECIAL.values():
        return f"{n} {r[i.rd]}, {r[i.rs]}, {r[i.rt]}"
    if n.startswith("bltz") or n.startswith("bgez") or n in ("blez", "bgtz"):
        return f"{n} {r[i.rs]}, 0x{i.target:08X}"
    if n in ("beq", "bne"):
        return f"{n} {r[i.rs]}, {r[i.rt]}, 0x{i.target:08X}"
    if n in ("j", "jal"):
        return f"{n} 0x{i.target:08X}"
    if n == "lui":
        return f"lui {r[i.rt]}, 0x{i.uimm:04X}"
    if n in ("andi", "ori", "xori"):
        return f"{n} {r[i.rt]}, {r[i.rs]}, 0x{i.uimm:04X}"
    if n in ("addi", "addiu", "slti", "sltiu"):
        return f"{n} {r[i.rt]}, {r[i.rs]}, {i.imm}"
    if n in LOADS or n in STORES:
        return f"{n} {r[i.rt]}, {i.imm}({r[i.rs]})"
    if n in ("lwc2", "swc2"):
        return f"{n} gte{i.rt}, {i.imm}({r[i.rs]})"
    if n in ("mfc0", "mtc0"):
        return f"{n} {r[i.rt]}, cop0r{i.rd}"
    if n in ("mfc2", "mtc2"):
        return f"{n} {r[i.rt]}, gte{i.rd}"
    if n in ("cfc2", "ctc2"):
        return f"{n} {r[i.rt]}, gtec{i.rd}"
    if n == "cop2":
        return f"cop2 0x{i.word & 0x1FFFFFF:07X}"
    return n
