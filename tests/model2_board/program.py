"""A made-up Model 2 game for the board's test: its ROM files and its
model2_game.py, no ROM involved. Its program does what the games of the family
do (the restart by IAC, the interrupts' vectors, a geometry program uploaded
and fed, timers, sound bytes, the players' inputs read as each board gives
them), and in between runs functions made of instructions picked at random, in
the same order every time. What it reads and works out it leaves in RAM, where
the recompiled program and the reference interpreter must leave the same.

Usage: python program.py FOLDER   (writes program.bin, data.bin and the rest
of a game's data/, and its model2_game.py)
"""
import os
import struct
import sys

G0, G13, FP = 16, 29, 31
SP = 1
R4, R5, R6, R7, R8, R9, R10, R11, R12, R13, R14, R15 = range(4, 16)

PRIMARY = {"b": 0x08, "call": 0x09, "ret": 0x0A, "bal": 0x0B, "bno": 0x10, "bg": 0x11, "be": 0x12, "bge": 0x13,
           "bl": 0x14, "bne": 0x15, "ble": 0x16, "bo": 0x17}
TESTS = {"testno": 0x20, "testg": 0x21, "teste": 0x22, "testge": 0x23, "testl": 0x24, "testne": 0x25, "testle": 0x26}
COBR = {"bbc": 0x30, "cmpobg": 0x31, "cmpobe": 0x32, "cmpobge": 0x33, "cmpobl": 0x34, "cmpobne": 0x35, "cmpoble": 0x36,
        "bbs": 0x37, "cmpibg": 0x39, "cmpibe": 0x3A, "cmpibge": 0x3B, "cmpibl": 0x3C, "cmpibne": 0x3D, "cmpible": 0x3E}
MEM = {"ldob": 0x80, "stob": 0x82, "bx": 0x84, "balx": 0x85, "callx": 0x86, "ldos": 0x88, "stos": 0x8A, "lda": 0x8C,
       "ld": 0x90, "st": 0x92, "ldl": 0x98, "stl": 0x9A, "ldt": 0xA0, "stt": 0xA2, "ldq": 0xB0, "stq": 0xB2,
       "ldib": 0xC0, "stib": 0xC2, "ldis": 0xC8, "stis": 0xCA}
TWO = {"notbit": 0x580, "and": 0x581, "andnot": 0x582, "setbit": 0x583, "notand": 0x584, "xor": 0x586, "or": 0x587,
       "nor": 0x588, "xnor": 0x589, "ornot": 0x58B, "clrbit": 0x58C, "notor": 0x58D, "nand": 0x58E, "alterbit": 0x58F,
       "addo": 0x590, "addi": 0x591, "subo": 0x592, "subi": 0x593, "shro": 0x598, "shrdi": 0x59A, "shri": 0x59B,
       "shlo": 0x59C, "rotate": 0x59D, "shli": 0x59E, "cmpinco": 0x5A4, "cmpinci": 0x5A5, "cmpdeco": 0x5A6,
       "cmpdeci": 0x5A7, "addc": 0x5B0, "subc": 0x5B2, "mulo": 0x701, "muli": 0x741}
DIVISIONS = {"remo": 0x708, "divo": 0x70B, "remi": 0x748, "divi": 0x74B}
COMPARE = {"cmpo": 0x5A0, "cmpi": 0x5A1, "concmpo": 0x5A2, "concmpi": 0x5A3, "scanbyte": 0x5AC,
           "chkbit": 0x5AE}
MOVES = {"mov": 0x5CC, "movl": 0x5DC, "movt": 0x5EC, "movq": 0x5FC}
FLOAT = {"addr": 0x78F, "subr": 0x78D, "mulr": 0x78C}
LONG = {"addrl": 0x79F, "subrl": 0x79D, "mulrl": 0x79C}
SMALL = {"sinrl": 0x69C, "cosrl": 0x69D, "tanrl": 0x69E, "exprl": 0x699, "roundrl": 0x69B, "movrl": 0x6D9,
         "sinr": 0x68C, "cosr": 0x68D, "tanr": 0x68E, "expr": 0x689, "roundr": 0x68B, "movr": 0x6C9}
PAIRED = {"atanrl": 0x690, "logrl": 0x692, "divrl": 0x79B, "cpysre": 0x6E2, "atanr": 0x680, "logepr": 0x681,
          "logr": 0x682, "remr": 0x683}
OTHER = {"not": 0x58A, "synmov": 0x600, "synmovq": 0x602, "scanbit": 0x641, "modac": 0x645, "modpc": 0x655,
         "flushreg": 0x66D, "emul": 0x670, "ediv": 0x671, "cvtir": 0x674, "cvtilr": 0x675, "scalerl": 0x676,
         "scaler": 0x677, "spanbit": 0x640, "dmovt": 0x644, "cmprl": 0x695, "sqrtrl": 0x698, "logbnrl": 0x69A,
         "logbnr": 0x68A, "cvtril": 0x6C1, "cvtzril": 0x6C3, "movre": 0x6E9, "cmpr": 0x685, "sqrtr": 0x688, "cvtri": 0x6C0,
         "cvtzri": 0x6C2, "movr": 0x6C9, "divr": 0x78B}
REG = {**TWO, **DIVISIONS, **COMPARE, **MOVES, **FLOAT, **LONG, **SMALL, **PAIRED, **OTHER}


class Lit(int):
    """A literal operand: 0 to 31, or a floating point register or constant"""


class Asm:
    """Just enough of an i960 assembler: labels, and a word list with fix-ups"""

    def __init__(self, base):
        self.base, self.words, self.labels, self.fixups = base, [], {}, []

    @property
    def here(self):
        return self.base + 4 * len(self.words)

    def label(self, name):
        self.labels[name] = self.here

    def align(self, to):
        while self.here % to:
            self.words.append(0)

    def word(self, *values):
        for v in values:
            if isinstance(v, str):
                self.fixups.append((len(self.words), "word", v))
                v = 0
            self.words.append(v & 0xFFFFFFFF)

    def reg(self, name, a=0, b=0, dst=0):
        op = REG[name]
        w = (op >> 4) << 24 | (op & 15) << 7 | int(dst) << 19 | int(b) << 14 | int(a)
        self.word(w | isinstance(a, Lit) << 11 | isinstance(b, Lit) << 12 | isinstance(dst, Lit) << 13)

    def jump(self, name, to=None):
        if to is not None:
            self.fixups.append((len(self.words), "ctrl", to))
        self.words.append(PRIMARY[name] << 24)

    def test(self, name, dst):
        self.words.append(TESTS[name] << 24 | dst << 19)

    def cobr(self, name, a, b, to):
        self.fixups.append((len(self.words), "cobr", to))
        self.words.append(COBR[name] << 24 | int(a) << 19 | int(b) << 14 | isinstance(a, Lit) << 13)

    def mem(self, name, reg, disp=0, base=None, index=None, scale=0, short=False):
        """disp(base)[index*scale]; short: an offset of 12 bits in the instruction itself"""
        w = MEM[name] << 24 | reg << 19
        if short:
            self.word(w | (0 if base is None else 1 << 13 | base << 14) | disp)
            return
        w |= 1 << 12
        if base is not None:
            w |= base << 14
        if index is not None:
            w |= index | scale << 7
        if disp == 0 and base is not None:
            self.word(w | (4 if index is None else 7) << 10)
        else:
            mode = 12 + (base is not None) + 2 * (index is not None)
            self.word(w | mode << 10, disp)

    def lda(self, value, reg):
        self.mem("lda", reg, value)

    def image(self):
        for at, kind, name in self.fixups:
            target = self.labels[name]
            offset = target - (self.base + 4 * at)
            if kind == "word":
                self.words[at] = target
            elif kind == "ctrl":
                self.words[at] |= offset & 0x00FFFFFC
            else:
                assert -4096 <= offset < 4096
                self.words[at] |= offset & 0x1FFC
        return struct.pack("<%dI" % len(self.words), *self.words)


class Dice:
    """The same numbers in every Python"""

    def __init__(self, seed):
        self.state = seed

    def __call__(self, n):
        self.state = (self.state * 6364136223846793005 + 1442695040888963407) & (2**64 - 1)
        return (self.state >> 33) % n

    def pick(self, items):
        return items[self(len(items))]


# ---- The addresses ----
WORK = 0x500000
FRAMES, TIMERS, SOUND_LEFT, INPUTS, TGP_OUT, SUM = (WORK + 0x20 * n for n in range(6))
SCRATCH = 0x510000                          # 64 KB that the random functions read and write
STACK, IRQ_STACK, INT_TABLE = 0x520000, 0x530000, 0x540000
CODE, CODE_END, TGP_AT = 0x1000, 0x6000, 0x6000
FUNCTIONS = 24
TGP_WORDS = 40


# ---- The geometry program ----
FIFO_IN, FIFO_OUT, BANK = 0x21, 0x22, 0x23   # (its register file: 1, 2 and 3)
A, B, D = 0x10, 0x13, 0x19


def tgp_program():
    def move(src, dst, alu=0):               # register to register
        return 0x07 << 26 | alu << 21 | 7 << 18 | (6 << 6 | dst) << 9 | src

    def to_io(src, at):
        return 0x07 << 26 | 7 << 18 | (1 << 6 | src) << 9 | at

    def from_io(at, dst):
        return 0x07 << 26 | 7 << 18 | (4 << 6 | dst) << 9 | at
    nothing = move(A, A)
    p = [move(FIFO_IN, A), move(FIFO_IN, B),
         move(A, A, 0x08), move(A, A, 0x0D), move(D, FIFO_OUT),              # a * b
         move(A, A, 0x13), move(D, FIFO_OUT),                                # b + a
         move(A, A, 0x1A), move(D, FIFO_OUT)]                                # d + a, whole numbers
    for port, count in ((0x20, 4), (0x28, 2), (0x2A, 2)):                    # sine and cosine, 1/x, 1/sqrt(x)
        p.append(to_io(A, port))
        p += [w for k in range(count) for w in (from_io(port + k, D), move(D, FIFO_OUT))]
    p += [0x13 << 26 | 0x34, nothing]                                    # an ldi
    p += [0x2F << 26 | 0x16 << 20]                                           # and again
    assert len(p) < TGP_WORDS
    return p + [0] * (TGP_WORDS - len(p))


# ---- Functions picked at random ----
WORKING = [R4, R5, R6, R7, R8, R9, R10, R11, R12, R13]
FLOATS = [G0 + 8, G0 + 9, G0 + 10, G0 + 11]


def random_function(a, n, dice):
    a.align(16)
    a.label("random%d" % n)
    a.lda(SCRATCH + 0x400 * n, R14)
    for k, r in enumerate(WORKING):
        a.mem("ld", r, 4 * k, R14)
    a.reg("xor", G0, R4, R4)                                                 # g0: the caller's
    skips = 0

    def operand():
        return Lit(dice(32)) if dice(4) == 0 else dice.pick(WORKING)

    def address():
        """The rest of an instruction that reaches the scratch RAM, aligned or not"""
        kind = dice(5)
        if kind == 0:
            return dict(disp=dice(0x380), base=R14, short=True)
        if kind == 1:
            return dict(disp=0, base=R14)
        if kind == 2:
            return dict(disp=dice(0x380), base=R14)
        a.reg("and", Lit(31), dice.pick(WORKING), R15)
        scale = dice(5)
        return dict(disp=0 if kind == 3 else dice(0x180), base=R14, index=R15, scale=scale)

    def floats():
        for f in FLOATS:                                                     # from small whole numbers, so none overflows
            a.reg("shri", Lit(12 + dice(12)), dice.pick(WORKING), R15)
            a.reg("cvtir", R15, 0, f)
        for _ in range(3 + dice(5)):
            a.reg(dice.pick(list(FLOAT)), dice.pick(FLOATS), dice.pick(FLOATS + [Lit(0x16), Lit(0)]), dice.pick(FLOATS[:2]))
        a.reg("mulr", FLOATS[2], FLOATS[2], Lit(1))                          # fp1 = f*f + 1: neither 0 nor below it
        a.reg("addr", Lit(0x16), Lit(1), Lit(1))
        a.reg("divr", Lit(1), dice.pick(FLOATS), dice.pick([FLOATS[3], Lit(2)]))
        a.reg("sqrtr", Lit(1), 0, dice.pick(FLOATS[:2]))
        a.reg("cmpr", dice.pick(FLOATS), dice.pick(FLOATS))
        a.test(dice.pick(list(TESTS)), dice.pick(WORKING))
        a.reg("mov", Lit(3), 0, R15)                     # AC's rounding mode, one of four
        a.reg("shlo", Lit(30), R15, R15)
        a.mem("lda", 3, dice(4) << 30)
        a.reg("modac", R15, 3, 3)
        small = FLOATS[2]
        a.reg("divr", Lit(1), small, small)
        a.reg("cvtri", small, 0, dice.pick(WORKING))
        a.reg("cvtzri", small, 0, dice.pick(WORKING))
        a.reg("movr", dice.pick(FLOATS), 0, Lit(3))

    def longs():
        """The long reals, in pairs of registers and in fp0-fp3, and what sits between them and the rest"""
        pairs = FLOATS[::2]
        for f in pairs:
            a.reg("shri", Lit(20 + dice(8)), dice.pick(WORKING), R15)        # up to 2048 either way
            a.reg("cvtilr", R15, 0, f)
        for _ in range(3 + dice(4)):
            a.reg(dice.pick(list(LONG)), dice.pick(pairs), dice.pick(pairs + [Lit(0x16), Lit(0)]), dice.pick(pairs[:1] + [Lit(2)]))
        a.reg("mulrl", pairs[1], pairs[1], Lit(1))                           # fp1 = x*x + 1: neither 0 nor below it
        a.reg("addrl", Lit(0x16), Lit(1), Lit(1))
        a.reg("divrl", Lit(1), dice.pick(pairs), Lit(3))                     # fp3: a half at most, or x/(y*y + 1)
        a.reg("divrl", Lit(1), pairs[1], Lit(3))
        for _ in range(3):
            to = dice.pick(pairs[:1] + [Lit(0), Lit(2)])
            kind = dice(5)
            if kind < 2:
                m = dice.pick(list(SMALL))
                a.reg(m, Lit(3), 0, to)
            elif kind < 4:
                m = dice.pick(list(PAIRED))
                a.reg(m, Lit(1), dice.pick([Lit(3), Lit(0x16)]), to)
            else:
                m = dice.pick(["sqrtrl", "logbnrl", "logbnr", "scaler", "scalerl"])
                a.reg(m, Lit(dice(9)) if m.startswith("scale") else Lit(1), Lit(3), to)
            if not isinstance(to, Lit) and not m.endswith("rl") and m != "cpysre":
                a.reg("cvtilr", Lit(dice(32)), 0, to)                        # a single real in there is no long one
        a.reg("cmprl", dice.pick(pairs + [Lit(2)]), dice.pick(pairs + [Lit(0x16)]))
        a.test(dice.pick(list(TESTS)), dice.pick(WORKING))
        a.reg("cvtril", Lit(1), 0, dice.pick([4, 6, 8, 10, 12]))
        a.reg("cvtzril", Lit(2 if dice(2) else 3), 0, dice.pick([4, 6, 8, 10, 12]))
        words = dice.pick([4, 8])
        a.reg("movre", Lit(dice.pick([1, 3, 0x16, 0])), 0, words)
        a.reg("movre", words, 0, Lit(2))

    for _ in range(26):
        kind = dice(22)
        if kind < 7:
            a.reg(dice.pick(list(TWO)), operand(), operand(), dice.pick(WORKING))
        elif kind < 9:
            a.reg(dice.pick(list(COMPARE)), operand(), operand())
            a.test(dice.pick(list(TESTS)), dice.pick(WORKING))
        elif kind == 9:
            a.reg(dice.pick(list(DIVISIONS)), Lit(1 + dice(31)), dice.pick(WORKING), dice.pick(WORKING))
        elif kind == 10:
            m, regs = dice.pick([("mov", WORKING), ("movl", [4, 6, 8, 10, 12]), ("movt", [4, 8]), ("movq", [4, 8])])
            a.reg(m, dice.pick([dice.pick(regs), Lit(dice(32))]), 0, dice.pick(regs))
        elif kind == 11:
            a.reg(dice.pick(["not", "scanbit", "spanbit", "dmovt"]), operand(), 0, dice.pick(WORKING))
        elif kind == 12:
            floats()
        elif kind < 17:
            m, regs = dice.pick([("ldob", WORKING), ("stob", WORKING), ("ldos", WORKING), ("stos", WORKING), ("ld", WORKING),
                                 ("st", WORKING), ("ldib", WORKING), ("ldis", WORKING), ("stib", WORKING), ("stis", WORKING),
                                 ("ldl", [4, 6, 8, 10, 12]), ("stl", [4, 6, 8, 10, 12]), ("ldt", [4, 8]), ("stt", [4, 8]),
                                 ("ldq", [4, 8]), ("stq", [4, 8]), ("lda", WORKING)])
            where = address()
            a.mem(m, dice.pick(regs), **where)
        elif kind == 17:
            longs()
        elif kind == 18:
            a.reg("emul", operand(), operand(), dice.pick([4, 6, 8, 10, 12]))
        else:                                                                # over one instruction, or not
            skips += 1
            to = "random%d_%d" % (n, skips)
            if kind == 19:
                a.reg("cmpi", operand(), operand())
                a.jump(dice.pick(["bno", "bg", "be", "bge", "bl", "bne", "ble"]), to)
            else:
                a.cobr(dice.pick(list(COBR)), operand(), dice.pick(WORKING), to)
            a.reg("addo", Lit(dice(32)), dice.pick(WORKING), dice.pick(WORKING))
            a.label(to)
    if n % 3 == 0:                                                           # ediv: an even pair, and a divisor above its top half
        a.reg("mov", Lit(0), 0, R5)
        a.reg("ediv", Lit(7), R4, R6)
    for k, r in enumerate(WORKING):
        a.mem("st", r, 4 * k, R14)
    a.reg("xor", R4, G0, G0)
    a.jump("ret")


# ---- The program ----
def program():
    a = Asm(CODE)
    # As it starts: the restart that the family's programs do, an IAC message with new tables
    a.label("reset")
    a.lda(0xFF000010, R4)
    a.mem("lda", R5, 0)
    a.fixups.append((len(a.words) - 1, "word", "restart_message"))
    a.reg("synmovq", R4, R5)
    a.jump("b", "reset")
    # and here it goes on
    a.align(16)
    a.label("start")
    # The interrupt table to RAM: the CPU writes the requests it leaves waiting there
    a.mem("lda", R4, 0)
    a.fixups.append((len(a.words) - 1, "word", "interrupt_table"))
    a.lda(INT_TABLE, R5)
    a.lda(260, R6)
    a.label("copy_table")
    a.mem("ld", R7, 0, R4)
    a.mem("st", R7, 0, R5)
    a.reg("addo", Lit(4), R4, R4)
    a.reg("addo", Lit(4), R5, R5)
    a.reg("cmpdeco", Lit(1), R6, R6)
    a.jump("bl", "copy_table")
    a.lda(0xFF000004, R4)                                                    # the vectors of the four lines
    a.mem("lda", R5, 0)
    a.fixups.append((len(a.words) - 1, "word", "vectors"))
    a.reg("synmov", R4, R5)
    # Something in the scratch RAM to start from
    a.lda(SCRATCH, R4)
    a.lda(0x4000, R5)
    a.lda(0x12345678, R6)
    a.lda(1103515245, R8)
    a.label("fill")
    a.reg("mulo", R8, R6, R6)
    a.reg("addo", Lit(17), R6, R6)
    a.reg("rotate", Lit(7), R6, R7)
    a.mem("st", R7, 0, R4)
    a.reg("addo", Lit(4), R4, R4)
    a.reg("cmpdeco", Lit(1), R5, R5)
    a.jump("bl", "fill")
    a.jump("call", "upload_tgp")
    a.lda(0x01C80000, R4)                                                    # the UART: its mode, then transmit on
    a.lda(0x4E, R5)
    a.mem("stob", R5, 2, R4)
    a.reg("mov", Lit(1), 0, R5)
    a.mem("stob", R5, 2, R4)
    a.lda(0x10000000, R4)
    a.reg("mov", Lit(4), 0, R5)
    a.mem("st", R5, 0, R4)                                                   # 3D at every frame
    a.lda(0xE80004, R4)
    a.lda(0x43D, R5)
    a.mem("st", R5, 0, R4)                                                   # vblank, the timers and the sound's
    a.lda(0x1F0000, R4)
    a.reg("mov", Lit(0), 0, R5)
    a.reg("modpc", R4, R4, R5)                                               # priority 0: they may come
    # Round and round
    a.reg("mov", Lit(0), 0, R10)
    a.label("round")
    a.lda(0xF00000, R4)                                                      # timers 0 and 1, and what they have left
    a.lda(0x1234, R5)
    a.mem("st", R5, 0, R4)
    a.lda(0x4321, R5)
    a.mem("st", R5, 4, R4)
    for n in range(FUNCTIONS):
        a.reg("mov", R10, 0, G0)
        a.jump("call", "random%d" % n)
        a.lda(SUM, R4)
        a.mem("ld", R5, 0, R4)
        a.reg("rotate", Lit(5), R5, R5)
        a.reg("xor", R5, G0, R5)
        a.mem("st", R5, 0, R4)
        if n % 6 == 0:
            a.mem("ld", R6, 0xF00000)
            a.mem("st", R6, 4 + n // 6 * 4, R4)
    a.reg("mov", Lit(9), 0, G0)
    a.jump("call", "deep")
    a.jump("call", "video")
    a.jump("call", "feed_tgp")
    a.jump("call", "read_inputs")
    a.reg("addo", Lit(1), R10, R10)
    a.mem("ld", R4, SOUND_LEFT)                                              # five more sound bytes when the last ones went
    a.cobr("cmpobne", Lit(0), R4, "round")
    a.reg("mov", Lit(5), 0, R4)
    a.mem("st", R4, SOUND_LEFT)
    a.jump("call", "sound_byte")
    a.jump("b", "round")

    a.align(16)
    a.label("deep")                                                          # deeper than the CPU's four register sets
    a.mem("lda", SP, 16, SP)
    a.mem("st", G0, 64, FP)
    a.reg("addo", G0, G0, R4)
    a.cobr("cmpobe", Lit(0), G0, "bottom")
    a.reg("subo", Lit(1), G0, G0)
    a.jump("call", "deep")
    a.mem("ld", R5, 64, FP)
    a.reg("addo", R5, R4, R5)
    a.reg("addo", R5, G0, G0)
    a.jump("ret")
    a.label("bottom")
    a.reg("flushreg")
    a.jump("ret")

    a.align(16)
    a.label("video")                                                         # the RAMs through their mirrors, and back
    a.lda(SUM + 0x14, R4)
    a.mem("ld", R9, 0, R4)
    for at in (0x01110000, 0x01180000, 0x01800000, 0x01810000, 0x12200000, 0x12600000, 0x12800000, 0x01D80000, 0x00950000,
               0x00210000, 0x01D00100):
        a.lda(at, R5)
        a.reg("addo", Lit(at >> 16 & 31), R9, R9)
        a.reg("mov", Lit(12), 0, R6)
        a.mem("st", R9, 0, R5, R6, 2)
        a.mem("ldos", R7, 2, R5, R6, 2)
        a.reg("rotate", Lit(3), R9, R9)
        a.reg("xor", R7, R9, R9)
    for at in (0x01000000, 0x01080000, 0x12000000, 0x02000010, 0x00220020, 0x00000800, 0x0098000C, 0x00980030, 0x10000000):
        a.mem("ld", R7, at)                                                  # the same RAM where it really is; data ROM; registers
        a.reg("rotate", Lit(3), R9, R9)
        a.reg("xor", R7, R9, R9)
    a.mem("st", R9, 0, R4)
    a.jump("ret")

    a.align(16)
    a.label("upload_tgp")
    a.lda(0x980000, R4)
    a.lda(0x80000000, R5)
    a.mem("st", R5, 0, R4)
    a.lda(TGP_AT, R6)
    a.lda(0x884000, R7)
    a.lda(TGP_WORDS, R8)
    a.label("upload")
    a.mem("ld", R9, 0, R6)
    a.mem("st", R9, 0, R7)
    a.reg("addo", Lit(4), R6, R6)
    a.reg("cmpdeco", Lit(1), R8, R8)
    a.jump("bl", "upload")
    a.reg("mov", Lit(0), 0, R5)
    a.mem("st", R5, 0, R4)
    a.jump("ret")

    a.align(16)
    a.label("feed_tgp")                                                      # two numbers in, 11 out, and into the display list
    a.lda(0x884000, R4)
    a.reg("cvtir", R10, 0, R5)
    a.mem("ld", R6, FRAMES)
    a.reg("addo", Lit(3), R6, R6)
    a.reg("cvtir", R6, 0, R6)
    a.mem("st", R5, 0, R4)
    a.mem("st", R6, 0, R4)
    a.lda(0x801008, R7)
    a.lda(0x1000, R8)
    a.mem("st", R8, 0, R7)
    a.lda(0x804000, R7)
    a.lda(TGP_OUT, R9)
    a.reg("mov", Lit(11), 0, R8)
    a.reg("mov", Lit(0), 0, R11)
    a.label("take")
    a.mem("ld", R12, 0, R4)
    a.mem("st", R12, 0, R7)
    a.reg("rotate", Lit(9), R11, R11)
    a.reg("xor", R12, R11, R11)
    a.reg("cmpdeco", Lit(1), R8, R8)
    a.jump("bl", "take")
    a.mem("ld", R12, 0, R9)
    a.reg("addo", R11, R12, R12)
    a.mem("st", R12, 0, R9)
    a.mem("ld", R12, 0x980004)                                               # nothing left in it
    a.mem("st", R12, 4, R9)
    a.jump("ret")

    a.align(16)
    a.label("read_inputs")                                                   # as each board gives them; the other answers nothing
    a.lda(0x01C00000, R4)
    a.lda(INPUTS, R5)
    a.reg("mov", Lit(1), 0, R6)                                              # the original's: a command, and wait for it
    a.mem("stob", R6, 0x40, R4)
    a.label("wait_inputs")
    a.mem("ldob", R7, 0x40, R4)
    a.cobr("cmpobe", Lit(1), R7, "wait_inputs")
    a.reg("mov", Lit(0), 0, R8)
    for offset in (0x10, 0x12, 0x16, 0x42, 0x100, 0x102, 0x104, 0x106, 0x108, 0x10A, 0x10C, 0x10E, 0x110):
        a.mem("ldob", R7, offset, R4)
        a.reg("rotate", Lit(5), R8, R8)
        a.reg("xor", R7, R8, R8)
    for port in (0x02, 0x04, 0x06, 0x0C):                                    # the 2A's: the ports, and the guns one byte at a time
        a.mem("ldob", R7, port, R4)
        a.reg("rotate", Lit(5), R8, R8)
        a.reg("xor", R7, R8, R8)
    a.reg("mov", Lit(0), 0, R9)
    a.label("gun")
    a.mem("stob", R9, 0x14, R4)
    a.mem("ldob", R7, 0x18, R4)
    a.reg("rotate", Lit(5), R8, R8)
    a.reg("xor", R7, R8, R8)
    a.reg("addo", Lit(1), R9, R9)
    a.cobr("cmpobg", Lit(9), R9, "gun")
    a.mem("st", R8, 0, R5)
    a.mem("ld", R7, 4, R5)
    a.reg("addo", R7, R8, R7)
    a.mem("st", R7, 4, R5)
    a.jump("ret")

    # The interrupts' handlers. What they use is their own: they have their own local registers
    a.align(16)
    a.label("vblank")
    a.mem("ld", R4, FRAMES)
    a.reg("addo", Lit(1), R4, R4)
    a.mem("st", R4, FRAMES)
    a.reg("not", Lit(1), 0, R5)
    a.mem("st", R5, 0xE80000)
    a.jump("ret")

    a.align(16)
    a.label("timer")
    a.mem("ld", R4, 0xE80000)
    a.lda(0x3FC, R5)
    a.reg("and", R4, R5, R4)
    a.reg("not", R4, 0, R5)
    a.mem("st", R5, 0xE80000)
    a.lda(TIMERS, R6)
    a.mem("ld", R7, 0, R6)
    a.reg("addo", R4, R7, R7)
    a.mem("st", R7, 0, R6)
    a.jump("ret")

    a.align(16)
    a.label("sound")                                                         # the last byte went: the next, if any is left
    a.lda(0x400, R4)
    a.reg("not", R4, 0, R5)
    a.mem("st", R5, 0xE80000)
    a.mem("ld", R6, SOUND_LEFT)
    a.cobr("cmpobe", Lit(0), R6, "sound_end")
    a.reg("subo", Lit(1), R6, R6)
    a.mem("st", R6, SOUND_LEFT)
    a.cobr("cmpobe", Lit(0), R6, "sound_end")
    a.jump("call", "sound_byte")
    a.label("sound_end")
    a.jump("ret")

    a.align(16)
    a.label("sound_byte")
    a.mem("ld", R4, FRAMES)
    a.mem("stob", R4, 0x01C80000)
    a.jump("ret")

    dice = Dice(20261231)
    for n in range(FUNCTIONS):
        random_function(a, n, dice)
    assert a.here <= CODE_END - 0x40, hex(a.here)

    # What the CPU reads first: SAT, PRCB, where to begin; and the tables they point to
    a.labels.update(restart_message=0x240, vectors=0x250, interrupt_table=0x400)
    head = Asm(0)
    head.labels = a.labels
    head.word(0x100, 0x180, 0, "reset")
    tables = {0x100 + 152: 0x900, 0x180 + 20: 0x400, 0x180 + 24: IRQ_STACK,  # (SAT: the system procedures' table)
              0x1C0 + 20: INT_TABLE, 0x1C0 + 24: STACK,                      # the PRCB it restarts with
              0x240: 0x93000000, 0x244: 0x100, 0x248: 0x1C0, 0x24C: a.labels["start"], 0x250: 0xA2927252}
    for vector, handler in ((0x52, "vblank"), (0x92, "timer"), (0xA2, "sound")):
        tables[0x400 + 36 + (vector - 8) * 4] = a.labels[handler]
    rom = bytearray(0x10000)
    code = a.image()
    rom[CODE:CODE + len(code)] = code
    rom[0:16] = head.image()
    for at, value in tables.items():
        struct.pack_into("<I", rom, at, value)
    struct.pack_into("<%dI" % TGP_WORDS, rom, TGP_AT, *tgp_program())
    return bytes(rom), a.labels


# ---- The sound program (2A-CRX): the 68000 and the SCSP ----
def sound_program():
    """Each byte that comes by MIDI is a note: the key-on of a voice that plays a wave the program
    made in RAM, at the byte's pitch. In between it counts"""
    rom = bytearray(0x80000)
    base, start, handler = 0x600000, 0x600400, 0x600500
    code = []

    def long(op, *values):
        code.append(op)
        for v in values:
            code.extend((v >> 16 & 0xFFFF, v & 0xFFFF))

    def move_w(value, to):                                                   # move.w #value, (to).l
        code.extend((0x33FC, value, to >> 16, to & 0xFFFF))
    long(0x23FC, handler, 0x6C)                                              # move.l #handler, $6c.l: interrupt level 3
    move_w(0x020F, 0x100400)                                                 # volume
    long(0x41F9, 0x2000)                                                     # lea $2000.l, a0
    code += [0x343C, 0x00FF, 0x363C, 0x8000]                                 # move.w #255, d2; move.w #$8000, d3
    code += [0x30C3, 0x0643, 0x0100, 0x51CA, 0xFFF8]                         # move.w d3, (a0)+; addi.w #$100, d3; dbra d2
    for register, value in ((0x02, 0x2000), (0x04, 0), (0x06, 0x00FF), (0x08, 0x001F), (0x0A, 0x001F), (0x0C, 0x0010),
                            (0x16, 0xC000)):
        move_w(value, 0x100000 + register)                                   # voice 0: the wave, its envelope, straight out
    move_w(0x0008, 0x100424)                                                 # the MIDI input's interrupt: level 3
    move_w(0x0008, 0x100426)
    move_w(0x0008, 0x10041E)
    code += [0x46FC, 0x2000]                                                 # move #$2000, sr
    code += [0x5281, 0xE799, 0x6100, 0x0004, 0x60F6]                         # addq.l #1,d1; rol.l #3,d1; bsr.w +4; bra.s back
    code += [0xB384, 0x4E75]                                                 # eor.l d1, d4; rts
    struct.pack_into(">%dH" % len(code), rom, start - base, *code)
    assert start + 2 * len(code) < handler
    code = []
    long(0x3039, 0x100404)                                                   # move.w $100404.l, d0
    code += [0x0240, 0x00FF, 0xE748]                                         # andi.w #$ff, d0; lsl.w #3, d0
    long(0x33C0, 0x100010)                                                   # move.w d0, $100010.l
    move_w(0x1820, 0x100000)                                                 # key on
    move_w(0x0008, 0x100422)                                                 # and the interrupt is answered
    code += [0x4E73]                                                         # rte
    struct.pack_into(">%dH" % len(code), rom, handler - base, *code)
    struct.pack_into(">2I", rom, 0, 0x1000, start)
    struct.pack_into(">I", rom, 0x6C, handler)
    return bytes(rom)


def noise(count, seed):
    dice = Dice(seed)
    return struct.pack("<%dI" % count, *(dice(1 << 31) for _ in range(count)))


def main():
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    rom, labels = program()
    game = (f'NAME = "Made Up"\nSET = "madeup"\nCODE_END = {CODE_END:#x}\nTGP_PROGRAM = ({TGP_AT:#x}, {TGP_WORDS})\n'
            'REGIONS = {"program": dict(stride=4, chunk=2, swap=False, files=[])}\n')
    files = {"program.bin": rom, "data.bin": noise(0x4000, 1), "tgp_tables.bin": noise(0x10000, 2),
             "copro_data.bin": noise(0x100, 3), "model2_game.py": game.encode(),
             "textures.bin": noise(0x1000, 5), "polygons.bin": noise(0x1000, 6),
             "sound_program.bin": sound_program(), "sound_samples.bin": noise(0x400, 4),
             "seeds.txt": b"%x\n" % labels["start"]}
    for name, data in files.items():
        with open(os.path.join(out, name), "wb") as f:
            f.write(data)


if __name__ == "__main__":
    main()
