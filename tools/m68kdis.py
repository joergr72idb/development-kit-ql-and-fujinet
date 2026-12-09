"""m68kdis.py - a 68000 disassembler (Motorola syntax, as vasm and as68 read it) for tools/ql_mcp.py.

    dis(read, addr, sym=None) -> (text, length)
read(addr) returns the byte at addr (an int), sym(addr) a name for an address or None.
Only the 68000/68008 instruction set (the QL's CPU); anything else is shown as dc.w.
"""

CC = ["t", "f", "hi", "ls", "cc", "cs", "ne", "eq", "vc", "vs", "pl", "mi", "ge", "lt", "gt", "le"]
SZ = {0: "b", 1: "w", 2: "l"}


class Bad(Exception):
    pass


class _D:
    def __init__(self, read, addr, sym):
        self.read, self.start, self.pc, self.sym = read, addr, addr, sym

    def w(self):
        v = self.read(self.pc) << 8 | self.read(self.pc + 1)
        self.pc += 2
        return v

    def l(self):
        return self.w() << 16 | self.w()

    def sw(self):
        v = self.w()
        return v - 0x10000 if v & 0x8000 else v

    def addr(self, a):
        a &= 0xFFFFFFFF
        n = self.sym(a) if self.sym else None
        return n if n else f"${a:X}"

    @staticmethod
    def hx(v):
        return f"${v:X}" if v > 9 else str(v)

    def imm(self, size):
        if size == 0:
            return "#" + self.hx(self.w() & 0xFF)
        if size == 1:
            return "#" + self.hx(self.w())
        return "#" + self.hx(self.l())

    def ea(self, mode, reg, size=1):
        if mode == 0:
            return f"d{reg}"
        if mode == 1:
            return f"a{reg}"
        if mode == 2:
            return f"(a{reg})"
        if mode == 3:
            return f"(a{reg})+"
        if mode == 4:
            return f"-(a{reg})"
        if mode == 5:
            return f"{self.sdisp(self.sw())}(a{reg})"
        if mode == 6:
            return self.index(f"a{reg}")
        if reg == 0:
            v = self.sw()
            return self.addr(v & 0xFFFFFFFF) + ".w"
        if reg == 1:
            return self.addr(self.l())
        if reg == 2:
            here = self.pc
            return f"{self.addr(here + self.sw())}(pc)"
        if reg == 3:
            return self.index("pc")
        if reg == 4:
            return self.imm(size)
        raise Bad

    @staticmethod
    def sdisp(d):
        return f"-${-d:X}" if d < 0 else f"${d:X}" if d > 9 else str(d)

    def index(self, base):
        here = self.pc
        ext = self.w()
        d = ext & 0xFF
        d = d - 0x100 if d & 0x80 else d
        r = f"{'a' if ext & 0x8000 else 'd'}{(ext >> 12) & 7}.{'l' if ext & 0x800 else 'w'}"
        if base == "pc":
            return f"{self.addr(here + d)}(pc,{r})"
        return f"{self.sdisp(d)}({base},{r})"


def regmask(mask, predec):
    if predec:
        mask = int(f"{mask:016b}"[::-1], 2)
    names = [f"d{i}" for i in range(8)] + [f"a{i}" for i in range(8)]
    out, i = [], 0
    while i < 16:
        if mask >> i & 1:
            j = i
            while j + 1 < 16 and mask >> (j + 1) & 1 and (j + 1) // 8 == i // 8:
                j += 1
            out.append(names[i] if i == j else f"{names[i]}-{names[j]}")
            i = j + 1
        else:
            i += 1
    return "/".join(out) or "#0"


def _one(d):
    op = d.w()
    hi, mode, reg = op >> 12, op >> 3 & 7, op & 7
    rx, opm = op >> 9 & 7, op >> 6 & 7
    size = op >> 6 & 3

    if hi == 0:
        if op & 0x100 and mode == 1:                                    # movep
            sz = "l" if op & 0x40 else "w"
            disp = d.sdisp(d.sw())
            return (f"movep.{sz} d{rx},{disp}(a{reg})" if op & 0x80 else f"movep.{sz} {disp}(a{reg}),d{rx}")
        if op & 0x100 or rx == 4:                                       # btst bchg bclr bset
            name = ["btst", "bchg", "bclr", "bset"][size]
            src = f"d{rx}" if op & 0x100 else "#" + str(d.w() & 0xFF)
            return f"{name} {src},{d.ea(mode, reg, 0)}"
        names = {0: "ori", 1: "andi", 2: "subi", 3: "addi", 5: "eori", 6: "cmpi"}
        if rx not in names or size == 3:
            raise Bad
        if op & 0x3F == 0x3C and rx in (0, 1, 5):
            if size == 0:
                return f"{names[rx]} {d.imm(0)},ccr"
            if size == 1:
                return f"{names[rx]} {d.imm(1)},sr"
            raise Bad
        src = d.imm(size)
        return f"{names[rx]}.{SZ[size]} {src},{d.ea(mode, reg, size)}"

    if hi in (1, 2, 3):                                                 # move, movea
        sz = {1: 0, 3: 1, 2: 2}[hi]
        src = d.ea(mode, reg, sz)
        dmode = op >> 6 & 7
        if dmode == 1:
            if sz == 0:
                raise Bad
            return f"movea.{SZ[sz]} {src},a{rx}"
        return f"move.{SZ[sz]} {src},{d.ea(dmode, rx, sz)}"

    if hi == 4:
        if op == 0x4AFC:
            return "illegal"
        if op == 0x4E70:
            return "reset"
        if op == 0x4E71:
            return "nop"
        if op == 0x4E72:
            return f"stop #${d.w():04X}"
        if op == 0x4E73:
            return "rte"
        if op == 0x4E75:
            return "rts"
        if op == 0x4E76:
            return "trapv"
        if op == 0x4E77:
            return "rtr"
        if op & 0xFFF0 == 0x4E40:
            return f"trap #{op & 15}"
        if op & 0xFFF8 == 0x4E50:
            return f"link a{reg},#{d.sdisp(d.sw())}"
        if op & 0xFFF8 == 0x4E58:
            return f"unlk a{reg}"
        if op & 0xFFF0 == 0x4E60:
            return f"move.l a{reg},usp" if not op & 8 else f"move.l usp,a{reg}"
        if op & 0xFFC0 == 0x4E80:
            return f"jsr {d.ea(mode, reg)}"
        if op & 0xFFC0 == 0x4EC0:
            return f"jmp {d.ea(mode, reg)}"
        if op & 0xFFF8 == 0x4840:
            return f"swap d{reg}"
        if op & 0xFFC0 == 0x4840:
            return f"pea {d.ea(mode, reg)}"
        if op & 0xFFB8 == 0x4880:
            return f"ext.{'l' if op & 0x40 else 'w'} d{reg}"
        if op & 0xFB80 == 0x4880:                                       # movem
            mask = d.w()
            sz = "l" if op & 0x40 else "w"
            if op & 0x400:
                return f"movem.{sz} {d.ea(mode, reg)},{regmask(mask, False)}"
            return f"movem.{sz} {regmask(mask, mode == 4)},{d.ea(mode, reg)}"
        if op & 0xF1C0 == 0x41C0:
            return f"lea {d.ea(mode, reg)},a{rx}"
        if op & 0xF1C0 == 0x4180:
            return f"chk.w {d.ea(mode, reg, 1)},d{rx}"
        if op & 0xFFC0 == 0x40C0:
            return f"move.w sr,{d.ea(mode, reg)}"
        if op & 0xFFC0 == 0x44C0:
            return f"move.w {d.ea(mode, reg, 1)},ccr"
        if op & 0xFFC0 == 0x46C0:
            return f"move.w {d.ea(mode, reg, 1)},sr"
        if op & 0xFFC0 == 0x4800:
            return f"nbcd {d.ea(mode, reg)}"
        if op & 0xFFC0 == 0x4AC0:
            return f"tas {d.ea(mode, reg)}"
        names = {0x40: "negx", 0x42: "clr", 0x44: "neg", 0x46: "not", 0x4A: "tst"}
        if op >> 8 in names and size != 3:
            return f"{names[op >> 8]}.{SZ[size]} {d.ea(mode, reg, size)}"
        raise Bad

    if hi == 5:
        if size == 3:
            c = CC[op >> 8 & 15]
            if mode == 1:
                return f"db{'ra' if c == 'f' else c} d{reg},{d.addr(d.pc + d.sw())}"
            return f"s{c} {d.ea(mode, reg)}"
        q = rx or 8
        return f"{'subq' if op & 0x100 else 'addq'}.{SZ[size]} #{q},{d.ea(mode, reg, size)}"

    if hi == 6:
        c = op >> 8 & 15
        disp = op & 0xFF
        base = d.pc
        if disp == 0:
            disp, sz = d.sw(), ".w"
        else:
            disp, sz = (disp - 0x100 if disp & 0x80 else disp), ".s"
        name = "bra" if c == 0 else "bsr" if c == 1 else "b" + CC[c]
        return f"{name}{sz} {d.addr(base + disp)}"

    if hi == 7:
        if op & 0x100:
            raise Bad
        v = op & 0xFF
        return f"moveq #{v - 0x100 if v & 0x80 else v},d{rx}"

    if hi in (8, 0xC):
        if opm in (3, 7):
            name = ("divu" if opm == 3 else "divs") if hi == 8 else ("mulu" if opm == 3 else "muls")
            return f"{name}.w {d.ea(mode, reg, 1)},d{rx}"
        if op & 0x1F0 == 0x100:
            name = "sbcd" if hi == 8 else "abcd"
            return f"{name} -(a{reg}),-(a{rx})" if op & 8 else f"{name} d{reg},d{rx}"
        if hi == 0xC and op & 0x130 == 0x100 and opm in (5, 6):
            kind = op >> 3 & 0x1F
            if kind == 0x08:
                return f"exg d{rx},d{reg}"
            if kind == 0x09:
                return f"exg a{rx},a{reg}"
            if kind == 0x11:
                return f"exg d{rx},a{reg}"
            raise Bad
        name = "or" if hi == 8 else "and"
        sz = opm & 3
        if opm & 4:
            return f"{name}.{SZ[sz]} d{rx},{d.ea(mode, reg, sz)}"
        return f"{name}.{SZ[sz]} {d.ea(mode, reg, sz)},d{rx}"

    if hi in (9, 0xD):
        name = "sub" if hi == 9 else "add"
        if opm in (3, 7):
            sz = 1 if opm == 3 else 2
            return f"{name}a.{SZ[sz]} {d.ea(mode, reg, sz)},a{rx}"
        sz = opm & 3
        if opm & 4 and mode in (0, 1):
            return (f"{name}x.{SZ[sz]} -(a{reg}),-(a{rx})" if mode else f"{name}x.{SZ[sz]} d{reg},d{rx}")
        if opm & 4:
            return f"{name}.{SZ[sz]} d{rx},{d.ea(mode, reg, sz)}"
        return f"{name}.{SZ[sz]} {d.ea(mode, reg, sz)},d{rx}"

    if hi == 0xB:
        if opm in (3, 7):
            sz = 1 if opm == 3 else 2
            return f"cmpa.{SZ[sz]} {d.ea(mode, reg, sz)},a{rx}"
        sz = opm & 3
        if opm & 4:
            if mode == 1:
                return f"cmpm.{SZ[sz]} (a{reg})+,(a{rx})+"
            return f"eor.{SZ[sz]} d{rx},{d.ea(mode, reg, sz)}"
        return f"cmp.{SZ[sz]} {d.ea(mode, reg, sz)},d{rx}"

    if hi == 0xE:
        kinds = ["as", "ls", "rox", "ro"]
        lr = "l" if op & 0x100 else "r"
        if size == 3:
            return f"{kinds[rx & 3]}{lr}.w {d.ea(mode, reg)}"
        k = kinds[op >> 3 & 3]
        cnt = f"d{rx}" if op & 0x20 else f"#{rx or 8}"
        return f"{k}{lr}.{SZ[size]} {cnt},d{reg}"

    if hi == 0xA:
        return f"dc.w ${op:04X}  ; line A"
    if hi == 0xF:
        return f"dc.w ${op:04X}  ; line F"
    raise Bad


def dis(read, addr, sym=None):
    d = _D(read, addr, sym)
    try:
        text = _one(d)
    except Bad:
        d.pc = addr + 2
        text = f"dc.w ${(read(addr) << 8 | read(addr + 1)):04X}"
    return text, d.pc - addr
