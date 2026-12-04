"""Análisis estático del código MIPS: descubre funciones, bloques y tablas de saltos.

Estrategia (similar a la de los recompiladores estáticos modernos):
  1. Se parte del punto de entrada y se recorre el código siguiendo saltos.
  2. Cada destino de `jal` es una función nueva. También las direcciones de
     código construidas con `lui`+`addiu/ori` (punteros a función) y los
     punteros en datos que parecen inicios de función.
  3. Los `jr` que no son retornos se analizan buscando tablas de saltos
     (patrón lui/addiu/addu/lw/jr); si no se encuentra, el código generado
     usará un despacho dinámico.
"""
from __future__ import annotations
from dataclasses import dataclass, field
from .mips import decode, Insn, FLOW_NONE, FLOW_BRANCH, FLOW_JUMP, FLOW_CALL, FLOW_JR, FLOW_JALR
from .psxexe import PsxExe

BIOS_VECTORS = {0xA0, 0xB0, 0xC0}


@dataclass
class Function:
    entry: int
    insns: dict = field(default_factory=dict)       # addr -> Insn (incluye delay slots)
    labels: set = field(default_factory=set)        # direcciones que necesitan etiqueta
    jump_tables: dict = field(default_factory=dict)  # addr del jr -> lista de destinos
    indirect_jumps: set = field(default_factory=set)  # jr sin tabla detectada
    tail_calls: set = field(default_factory=set)
    calls: set = field(default_factory=set)

    @property
    def start(self) -> int:
        return min(self.insns) if self.insns else self.entry

    @property
    def end(self) -> int:
        return (max(self.insns) + 4) if self.insns else self.entry + 4


@dataclass
class AnalysisResult:
    exe: PsxExe
    functions: dict          # entry -> Function
    warnings: list
    stats: dict


class Analyzer:
    def __init__(self, exe: PsxExe, extra_entries=(), log=print):
        self.exe = exe
        self.log = log
        self.cache: dict[int, Insn] = {}
        self.entries: set[int] = {exe.pc}
        self.entries.update(a for a in extra_entries if exe.contains(a))
        self.warnings: list[str] = []

    # ---------------------------------------------------------------- utilidades
    def insn(self, addr: int) -> Insn | None:
        if addr in self.cache:
            return self.cache[addr]
        w = self.exe.word(addr)
        if w is None:
            return None
        i = decode(addr, w)
        self.cache[addr] = i
        return i

    def is_code_addr(self, addr: int) -> bool:
        return self.exe.contains(addr) and (addr & 3) == 0

    def looks_like_function(self, addr: int) -> bool:
        """Heurística para punteros encontrados en datos."""
        i = self.insn(addr)
        if i is None or not i.valid:
            return False
        # prólogo típico: addiu sp, sp, -N
        if i.name == "addiu" and i.rs == 29 and i.rt == 29 and i.imm < 0:
            return True
        # justo después de un "jr ra" + delay slot del bloque anterior
        p = self.insn(addr - 8)
        if p is not None and p.name == "jr" and p.rs == 31:
            return True
        return False

    def used_as_jump(self, addr: int, reg: int) -> bool:
        """¿El registro se usa como destino de jr/jalr en las próximas instrucciones?"""
        for k in range(12):
            i = self.insn(addr + 4 * k)
            if i is None or not i.valid:
                return False
            if i.name in ("jr", "jalr") and i.rs == reg:
                return True
            if reg in i.writes:
                return False
        return False

    # --------------------------------------------------------- recorrido básico
    def _walk(self, entry: int, func: Function | None, known_entries: set[int]):
        """Recorre el código alcanzable desde `entry`.
        Si `func` es None solo recolecta nuevas entradas (fase de descubrimiento)."""
        found = set()
        work = [entry]
        seen = set()
        while work:
            pc = work.pop()
            while True:
                if pc in seen:
                    break
                if pc != entry and pc in known_entries and func is not None:
                    # el flujo cae dentro de otra función -> llamada de cola
                    func.tail_calls.add(pc)
                    break
                i = self.insn(pc)
                if i is None:
                    break
                seen.add(pc)
                if func is not None:
                    func.insns[pc] = i
                if not i.valid:
                    break
                # constantes lui+addiu/ori que apuntan a código => posible función
                if i.name == "lui":
                    nxt = self.insn(pc + 4)
                    for k in range(1, 6):
                        n2 = self.insn(pc + 4 * k)
                        if n2 is None:
                            break
                        if n2.name in ("addiu", "ori") and n2.rs == i.rt:
                            val = (i.uimm << 16) + (n2.imm if n2.name == "addiu" else n2.uimm)
                            val &= 0xFFFFFFFF
                            if self.is_code_addr(val) and (self.looks_like_function(val)
                                                           or self.used_as_jump(pc + 4 * k + 4, n2.rt)):
                                found.add(val)
                            break
                        if i.rt in n2.writes:
                            break
                if not i.is_branchlike:
                    pc += 4
                    continue
                # instrucción de control de flujo: incluir su delay slot
                ds = self.insn(pc + 4)
                if ds is not None:
                    seen.add(pc + 4)
                    if func is not None:
                        func.insns[pc + 4] = ds
                if i.flow == FLOW_BRANCH:
                    link = i.name.endswith("al")
                    if link:
                        if self.is_code_addr(i.target):
                            found.add(i.target)
                            if func is not None:
                                func.calls.add(i.target)
                    else:
                        if self.is_code_addr(i.target):
                            if func is not None and i.target in known_entries and i.target != entry:
                                func.tail_calls.add(i.target)
                            else:
                                work.append(i.target)
                                if func is not None:
                                    func.labels.add(i.target)
                    pc += 8
                    if func is not None:
                        func.labels.add(pc)
                    continue
                if i.flow == FLOW_CALL:
                    if self.is_code_addr(i.target):
                        found.add(i.target)
                    if func is not None:
                        func.calls.add(i.target)
                    pc += 8
                    if func is not None:
                        func.labels.add(pc)
                    continue
                if i.flow == FLOW_JALR:
                    pc += 8
                    if func is not None:
                        func.labels.add(pc)
                    continue
                if i.flow == FLOW_JUMP:
                    t = i.target
                    if self.is_code_addr(t):
                        if t in known_entries and t != entry:
                            if func is not None:
                                func.tail_calls.add(t)
                        else:
                            work.append(t)
                            if func is not None:
                                func.labels.add(t)
                    break
                if i.flow == FLOW_JR:
                    if i.rs == 31:
                        break  # retorno
                    targets = self.find_jump_table(pc, i)
                    if targets:
                        if func is not None:
                            func.jump_tables[pc] = targets
                        for t in targets:
                            work.append(t)
                            if func is not None:
                                func.labels.add(t)
                    elif func is not None:
                        func.indirect_jumps.add(pc)
                    break
                break
        return found

    # ---------------------------------------------------------- tablas de saltos
    def find_jump_table(self, jr_addr: int, jr: Insn) -> list[int]:
        """Busca el patrón: lui rB,hi ; [addiu rB,rB,lo] ; addu rA,rB,rIdx ; lw rX,off(rA) ; jr rX"""
        reg = jr.rs
        lw = None
        a = jr_addr - 4
        for _ in range(8):
            i = self.insn(a)
            if i is None:
                return []
            if i.name == "lw" and i.rt == reg:
                lw = i
                break
            if reg in i.writes:
                return []
            a -= 4
        if lw is None:
            return []
        base_reg = lw.rs
        offset = lw.imm
        # buscar hacia atrás el addu que forma la dirección y el lui
        hi = None
        lo = 0
        bound = None
        regs = {base_reg}
        a = lw.addr - 4
        for _ in range(16):
            i = self.insn(a)
            if i is None:
                break
            if i.name == "addu" and i.rd in regs:
                regs |= {i.rs, i.rt}
            elif i.name == "addiu" and i.rt in regs and i.rs == i.rt:
                lo += i.imm
            elif i.name == "lui" and i.rt in regs and hi is None:
                hi = i.uimm << 16
            elif i.name == "sltiu" and bound is None:
                bound = i.uimm
            a -= 4
        far = False
        if hi is None:
            # base cargada antes en la función, p. ej. en el prólogo:
            #   lui v0,hi ; addiu s6,v0,lo  ...  addu v0,v0,s6 ; lw v0,0(v0) ; jr v0
            bases = [v for v in (self._const_reg(r, lw.addr) for r in regs) if v is not None]
            if len(bases) != 1:
                return []
            hi, far = bases[0], True
        table = (hi + lo + offset) & 0xFFFFFFFF
        # continuar buscando el límite (sltiu) un poco más atrás
        if bound is None:
            a2 = a
            for _ in range(10):
                i = self.insn(a2)
                if i is None:
                    break
                if i.name == "sltiu":
                    bound = i.uimm
                    break
                a2 -= 4
        targets = []
        limit = bound if bound and bound <= 4096 else 512
        for k in range(limit):
            w = self.exe.word(table + 4 * k)
            if w is None or not self.is_code_addr(w):
                break
            if far and abs(w - jr_addr) > 0x10000:
                break   # base deducida de lejos: solo destinos cercanos al jr
            targets.append(w)
        if not targets:
            return []
        if far and bound and len(targets) != bound:
            return []   # la tabla no encaja con el límite: mejor no fiarse
        return targets

    def _const_reg(self, reg: int, before: int, depth: int = 0) -> int | None:
        """Valor constante de `reg` justo antes de `before`, si la última
        escritura (hacia atrás, sin salir del prólogo de la función) es un
        lui o un addiu/ori sobre un registro que a su vez viene de un lui."""
        if reg == 0 or depth > 2:
            return None
        a = before - 4
        for _ in range(1024):
            i = self.insn(a)
            if i is None:
                return None
            if reg in i.writes:
                if i.name == "lui":
                    return (i.uimm << 16) & 0xFFFFFFFF
                if i.name in ("addiu", "ori") and i.rs != reg:
                    base = self._const_reg(i.rs, a, depth + 1) if i.rs else 0
                    if base is None:
                        return None
                    return (base + i.imm if i.name == "addiu" else base | i.uimm) & 0xFFFFFFFF
                return None
            if i.name == "addiu" and i.rt == 29 and i.rs == 29 and i.imm < 0:
                return None   # prólogo: el registro viene de fuera de la función
            a -= 4
        return None

    # ------------------------------------------------------------- fase 1 y 2
    def discover_entries(self):
        """Repite el recorrido hasta que no aparezcan funciones nuevas."""
        pending = list(self.entries)
        done = set()
        while pending:
            e = pending.pop()
            if e in done:
                continue
            done.add(e)
            for f in self._walk(e, None, self.entries):
                if f not in self.entries:
                    self.entries.add(f)
                    pending.append(f)
        # punteros a función en los datos (tablas de callbacks, vtables...)
        added = 0
        for off in range(0, len(self.exe.body) - 3, 4):
            w = int.from_bytes(self.exe.body[off:off + 4], "little")
            if self.is_code_addr(w) and w not in self.entries and self.looks_like_function(w):
                self.entries.add(w)
                added += 1
                for f in self._walk(w, None, self.entries):
                    if f not in self.entries:
                        self.entries.add(f)
                        pending.append(f)
        while pending:
            e = pending.pop()
            for f in self._walk(e, None, self.entries):
                if f not in self.entries:
                    self.entries.add(f)
                    pending.append(f)
        return added

    def run(self) -> AnalysisResult:
        self.log("Analizando el código del ejecutable…")
        from_data = self.discover_entries()
        self.log(f"  {len(self.entries)} funciones encontradas ({from_data} desde punteros en datos)")
        functions = {}
        for e in sorted(self.entries):
            f = Function(entry=e)
            f.labels.add(e)
            self._walk(e, f, self.entries)
            functions[e] = f
        n_insn = len({a for f in functions.values() for a in f.insns})
        n_tables = sum(len(f.jump_tables) for f in functions.values())
        n_ind = sum(len(f.indirect_jumps) for f in functions.values())
        n_invalid = sum(1 for f in functions.values() for i in f.insns.values() if not i.valid)
        if n_invalid:
            self.warnings.append(f"{n_invalid} instrucciones no reconocidas (posibles datos mezclados con código)")
        coverage = 100.0 * n_insn * 4 / max(1, len(self.exe.body))
        stats = {
            "funciones": len(functions),
            "instrucciones": n_insn,
            "tablas_de_saltos": n_tables,
            "saltos_indirectos": n_ind,
            "cobertura": coverage,
        }
        self.log(f"  {n_insn} instrucciones traducibles, {n_tables} tablas de saltos, "
                 f"{n_ind} saltos indirectos sin tabla; cobertura {coverage:.1f}% del ejecutable")
        return AnalysisResult(self.exe, functions, self.warnings, stats)
