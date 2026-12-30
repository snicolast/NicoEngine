"""Finds the reachable i960 code of a Model 2 game and its functions.

Seeds come from the hardware, not from guesses (MAME i960.cpp, device_reset,
take_interrupt and the calls opcode):
  - reset: the initial memory image at address 0 holds SAT (+0), PRCB (+4) and
    the first instruction (+12);
  - interrupts: PRCB+20 points at the interrupt table, vector v at +36+(v-8)*4;
  - system calls: SAT+152 points at the system procedure table, entry n at +48+n*4.
From there every static branch and call is followed (recursive descent). What
the program does its own way (where its code ends, the routines that read what
follows their call) is the game's file's (tools/model2/game.py).

Writes out/listing.asm, out/functions.txt and out/report.txt.

Usage: python analyze.py <the game's model2_game.py> [data/program.bin] [out]
(a game runs it through its own tools/analyze.py, which names its file)
"""
import os
import struct
import sys
from collections import Counter
from dataclasses import replace

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import game as game_file  # noqa: E402
from i960 import Decoder  # noqa: E402

# Address map (MAME model2.cpp: model2_base_mem, then model2o_mem or model2a_crx_mem)
BOARD_REGIONS = {
    "original": [(0x00200000, 0x0021FFFF, "RAM"),
                 (0x00220000, 0x0023FFFF, "program ROM (again)"),
                 (0x01C00000, 0x01C00FFF, "I/O board (dual-port RAM)"),
                 (0x01C80000, 0x01C80003, "UART")],
    "2a": [(0x00200000, 0x0023FFFF, "RAM (2A-CRX)"),
           (0x01C00000, 0x01C8FFFF, "I/O, UART")],
}
REGIONS = [
    (0x00000000, 0x001FFFFF, "program ROM"),
    (0x00500000, 0x005FFFFF, "work RAM"),
    (0x00800000, 0x00803FFF, "geometry (TGP) port"),
    (0x00900000, 0x0097FFFF, "buffer RAM"),
    (0x00980000, 0x0098003F, "copro/video control"),
    (0x00E00000, 0x00E00037, "CPU control"),
    (0x00E80000, 0x00E80007, "IRQ request/enable"),
    (0x00F00000, 0x00F0000F, "timers"),
    (0x01000000, 0x011FFFFF, "tilemaps (System 24)"),
    (0x01800000, 0x0181FFFF, "palette / colour tables"),
    (0x01A00000, 0x01A1FFFF, "comm board"),
    (0x01D00000, 0x01D03FFF, "backup SRAM"),
    (0x02000000, 0x03FFFFFF, "data ROM"),
]


DATA_ROM = 0x02000000    # where the i960 sees it


class Program(Decoder):
    """The i960's program with what its game's file says of it, and what the
    search learns on its way."""

    def __init__(self, image, game, data=b""):
        super().__init__(image)
        self.game = game
        self.data = data             # the data ROM, looked into for code pointers (game.py, COMPILED)
        self.size = len(image)
        self.code_end = self.size if game.CODE_END is None else game.CODE_END
        self.inline_text = set(game.INLINE_TEXT)
        self.continuations = set()   # code addresses loaded into g14 by hand (filled by discover)

    def rom32(self, a):
        """A word of the program or, where it is looked into, of the data ROM"""
        if 0 <= a - DATA_ROM <= len(self.data) - 4:
            return struct.unpack_from("<I", self.data, a - DATA_ROM)[0]
        return self.r32(a)


def region_of(a, board):
    for lo, hi, name in BOARD_REGIONS[board] + REGIONS:
        if lo <= a <= hi:
            return name
    return None


def seeds(d):
    sat, prcb, start = d.r32(0), d.r32(4), d.r32(12)
    out = {start: "reset"}
    int_tab = d.r32(prcb + 20)
    for v in range(8, 256):
        h = d.r32(int_tab + 36 + (v - 8) * 4)
        if h and h < d.size:
            out.setdefault(h, "interrupt %d" % v)
    sysproc = d.r32(sat + 152)
    for n in range(260):
        e = d.r32(sysproc + 48 + n * 4)
        if e and (e & 3) == 0 and e < d.size:
            out.setdefault(e, "system call %d" % n)
    return out, dict(sat=sat, prcb=prcb, start=start, int_tab=int_tab, sysproc=sysproc)


def is_inline_text(d, target, steps=12):
    """Routines called with `balx X, r14` that read a text placed right after the call and
    return past it (game.py, INLINE_TEXT). Some entries convert a number first and then run
    into the same tail."""
    if target in d.inline_text:
        return True
    if d.game.INLINE_TEXT_TAIL is None:
        return False
    a = target
    for _ in range(steps):
        if a == d.game.INLINE_TEXT_TAIL:
            d.inline_text.add(target)
            return True
        i = d.decode(a)
        if i.mnem is None or (i.ends and i.mnem != "b"):
            return False
        a = i.target if i.mnem == "b" else a + i.size
    return False


def is_inline_cstring(d, target, steps=4):
    """Routines reached with `bal X` (link in g14) that read a NUL-terminated byte string
    at g14 and return to the next word boundary (`ldob (g14)`, ..., then g14 += -g14 & 3;
    bx (g14))."""
    a = target
    for _ in range(steps):
        i = d.decode(a)
        if i.mnem is None:
            return False
        if i.mnem == "ldob" and i.f.get("mode") == 4 and i.f.get("abase") == 30:
            return True
        if i.mnem == "b":
            a = i.target
            continue
        if i.ends:
            return False
        a += i.size
    return False


def inline_data_end(d, target, ip):
    """Where execution resumes after a bal/balx to `target` placed at ip - size, or None
    when the callee takes no inline data."""
    if is_inline_text(d, target):
        return skip_inline_text(d, ip)
    if is_inline_cstring(d, target):
        while d.r32(ip & ~3) is not None and (d.r32(ip & ~3) >> (8 * (ip & 3))) & 0xFF:
            ip += 1
        return (ip + 1 + 3) & ~3
    return None


def skip_inline_text(d, ip):
    while True:
        w = d.r32(ip)
        ip += 4
        if w is None or w >> 24 == 0:
            return ip


IAC_PORT = 0xFF000010   # synmovq to this address sends an IAC message (MAME i960.cpp, send_iac)
NO_DEST = {"st", "stob", "stos", "stl", "stt", "stq", "stib", "stis", "cmpo", "cmpi", "cmpob", "cmpib",
           "cmpos", "cmpis", "concmpo", "concmpi", "chkbit", "scanbyte", "synmov", "synmovl", "synmovq",
           "b", "call", "ret", "bx", "callx", "calls", "mark", "fmark", "flushreg", "syncf"}


def written(mnem):
    """How many registers an instruction with a destination writes: `lda X, g1` before an
    `ldl ..., g0` says nothing of g1 any more."""
    if mnem in ("movq", "ldq"):
        return 4
    if mnem in ("movt", "ldt", "movre"):
        return 3
    return 2 if mnem in ("movl", "ldl", "emul", "ediv", "cvtril", "cvtzril") or mnem.endswith("rl") else 1


def discover(d, roots):
    """Recursive descent with constant tracking inside each straight run, so that
    `lda X, gN` followed by `callx (gN)` or an IAC reinit message is followed too.
    Returns {addr: Insn}, the function entry points and the extra seeds found."""
    insns, funcs, extra, tables = {}, set(roots), {}, {}
    work = list(roots)
    while work:
        ip = work.pop()
        consts = {}
        while ip not in insns and 0 <= ip < d.size:
            i = d.decode(ip)
            insns[ip] = i
            if i.mnem is None:
                break
            dest = i.f.get("srcdst")
            if i.indirect and i.mnem in ("callx", "balx", "bx") and i.f.get("mode") in (4, 13) \
                    and i.f["abase"] in consts:
                c = consts[i.f["abase"]]
                if isinstance(c, tuple):                 # pointer read from a table: follow every entry
                    entries = table_entries(d, c[1])
                    tables[ip] = (c[1], entries)
                    for e in entries:
                        if i.call:
                            funcs.add(e)
                        work.append(e)
                elif not (i.mnem == "bx" and c in d.continuations):
                    i = replace(i, target=(c + i.f.get("disp", 0)) & 0xFFFFFFFF, indirect=False)
                    insns[ip] = i
                # else `bx (gN)` back to a return address set by hand (lda X, g14): a leaf can also
                # be entered past that lda by a bal, so the target stays computed
                # (the generator's switch, else back to the bal caller)
            if i.mnem == "synmovq" and consts.get(i.f["src1"]) == IAC_PORT:
                msg = consts.get(i.f["src2"])
                if msg is not None and (d.r32(msg) or 0) >> 24 == 0x93:      # reinitialise
                    new_ip = d.r32(msg + 12)
                    extra[new_ip] = "IAC reinit (PRCB 0x%x)" % d.r32(msg + 8)
                    funcs.add(new_ip)
                    work.append(new_ip)
            if i.target is not None and i.target < d.size:
                if i.call:
                    funcs.add(i.target)
                work.append(i.target)
            if i.call:
                consts = {}                              # the callee may change globals
            elif i.mnem == "lda" and i.f.get("mode") in (0, 5, 12):
                consts[dest] = i.f["disp"] if i.f["mode"] != 5 else (ip + 8 + i.f["disp"]) & 0xFFFFFFFF
                if dest == 30 and consts[dest] < d.size and d.decode(consts[dest]).mnem:
                    # a return address set by hand (lda X, g14, then into a bal-style leaf)
                    d.continuations.add(consts[dest])
                    work.append(consts[dest])
            elif i.mnem == "ld" and i.f.get("mode") == 14 and i.f.get("scale") == 2:
                consts[dest] = ("table", i.f["disp"])     # ld TABLE[gN*4], dest
            elif i.mnem == "mov" and i.f.get("m1") and not i.f.get("s1"):
                consts[dest] = i.f["src1"]
            elif i.mnem == "mov" and not i.f.get("s1") and i.f["src1"] in consts:
                consts[dest] = consts[i.f["src1"]]
            elif dest is not None and i.mnem not in NO_DEST and not i.f.get("m3"):
                for n in range(written(i.mnem)):
                    consts.pop(dest + n, None)
            if i.ends:
                break
            ip += i.size
            if i.mnem in ("bal", "balx") and i.target is not None:
                ip = inline_data_end(d, i.target, ip) or ip
    return insns, funcs, extra, tables


def table_entries(d, base, limit=512):
    """Entries of a code pointer table, in the program or in the data ROM: stops at the first
    word that is not an aligned address inside the program whose first instruction decodes."""
    out = []
    for n in range(limit):
        e = d.rom32(base + 4 * n)
        if e is None or e == 0 or e & 3 or e >= d.code_end or d.decode(e).mnem is None:
            break
        out.append(e)
    return out


def plausible_code(d, a, n=24):
    for _ in range(n):
        i = d.decode(a)
        if i.mnem is None:
            return False
        if i.ends:
            return True
        a += i.size
    return True


def after_flow_end(d, a):
    if d.r32(a - 4) == 0x0A000000:                       # ret
        return True
    p = d.decode(a - 4)
    if p.mnem in ("b", "bx") and p.size == 4:
        return True
    p = d.decode(a - 8)
    return p.mnem is not None and p.size == 8 and p.ends


def after_data(d, a):
    """The word before `a` is not an instruction, nor the constant word of one (code that
    follows a table in the code area)."""
    if d.decode(a - 4).mnem is not None:
        return False
    p = d.decode(a - 8)
    return not (p.mnem is not None and p.size == 8)


def covered_words(insns):
    out = set()
    for a, i in insns.items():
        if i.mnem:
            out.update(range(a, a + i.size, 4))
    return out


def pointer_seeds(d, insns, roots, banned=()):
    """Programs keep code pointers in data: object tables in ROM, task steps stored in RAM.
    Words that point into the code area at an address that follows a ret/b/bx and decodes
    cleanly are taken as function starts. They are looked for in the data area, in the `lda`
    constants of known code and in the words of the code area that no known instruction covers
    (tables between functions); not in load addresses."""
    ldas = [a for a, i in insns.items() if i.mnem == "lda" and i.size == 8]
    # `lda HANDLER, rN; st rN, TASK_STEP(task)` sets the next step of a task: HANDLER is code
    # even when the words before it are data (a table of small ints, the floats an `ldt` reads)
    handlers = set()
    for a in ldas:
        n = d.decode(a + 8)
        if n.mnem == "st" and n.f.get("mema") and n.f.get("disp") == d.game.TASK_STEP and \
                n.f.get("srcdst") == insns[a].f.get("srcdst"):
            handlers.add(a + 4)
    start, end = d.game.CODE_START, d.code_end
    sources = [a + 4 for a in ldas]
    sources += range(end, d.size, 4)
    covered = covered_words(insns)
    sources += [a for a in range(start, end, 4) if a not in covered and a not in banned]
    out = {}
    for off in sources:
        v = d.r32(off)
        if v is None or v & 3 or not start <= v < end or v in out or v in roots:
            continue
        if v in insns:
            # a known instruction inside a function: a resumable state, set as a task's step is
            # (generated as a second entry, not a split)
            if insns[v].mnem:
                out[v] = "data pointer @0x%x (inside code)" % off
            continue
        if not plausible_code(d, v):
            continue
        if after_flow_end(d, v) or ((off >= end or off in handlers) and after_data(d, v)):
            out[v] = "data pointer @0x%x" % off
    return out


FUNCTION_ALIGN = 16      # where the i960's C compilers start a function


def free_starts(d, insns, roots):
    """The multiples of 16 that no known instruction covers and that decode as code"""
    covered = covered_words(insns)
    start, end = d.game.CODE_START, d.code_end
    return [a for a in range(-(-start // FUNCTION_ALIGN) * FUNCTION_ALIGN, end, FUNCTION_ALIGN)
            if a not in covered and a not in roots and plausible_code(d, a)]


def cover(d, start, covered):
    """Adds to `covered` the words of the function at `start`: what it reaches without a call,
    and where it comes back to when it goes into a leaf by hand (`lda X, g14`)"""
    work = [start]
    while work:
        ip = work.pop()
        while ip not in covered and 0 <= ip < d.size:
            i = d.decode(ip)
            if i.mnem is None:
                break
            covered.update(range(ip, ip + i.size, 4))
            if i.target is not None and not i.call:
                work.append(i.target)
            if i.mnem == "lda" and i.f["srcdst"] == 30 and i.f["mode"] in (0, 12):
                work.append(i.f["disp"])
            if i.ends:
                break
            ip += i.size


def compiled_functions(d, insns, roots):
    """The functions of a C compiler's program that nothing known reaches (game.py, COMPILED):
    the multiples of 16 that follow the end of another function, with or without zeros in
    between. In the order of the program, so that the blocks of a function that happen to
    start at one are known to be its own by then."""
    covered, out = covered_words(insns), {}
    for a in free_starts(d, insns, roots):
        if a in covered:
            continue
        before = a
        while before > a - FUNCTION_ALIGN + 4 and d.r32(before - 4) == 0:
            before -= 4
        if after_flow_end(d, before):
            out[a] = "after a function's end"
            cover(d, a, covered)
    return out


def pointed_functions(d, insns, roots):
    """And of what is left, those that follow a text or a table and that a word of the program
    or of the data ROM points at."""
    left, out = set(free_starts(d, insns, roots)), {}
    if not left:
        return out
    for name, image in (("program", d.img), ("data ROM", d.data)):
        for n, (v,) in enumerate(struct.iter_unpack("<I", image[:len(image) & ~3])):
            if v in left:
                out.setdefault(v, "pointer in the %s @0x%x" % (name, 4 * n))
    return out


def file_seeds(game):
    """seeds.txt beside the game's file: entry points found by running the game (one hex
    address per line)."""
    out = {}
    path = game.beside("seeds.txt")
    if os.path.exists(path):
        for line in open(path, encoding="utf-8"):
            line = line.split("#")[0].strip()
            if line:
                out[int(line, 16)] = "seen at run time"
    return out


def full_discovery(d):
    """Hardware seeds, then the run-time seeds file, then data pointers until nothing new."""
    roots, hdr = seeds(d)
    for a, why in file_seeds(d.game).items():
        roots.setdefault(a, why)
    # A word of the code area taken as a pointer can turn out to be part of an instruction found
    # later (an `ldt`'s constant): those are banned and the search starts again.
    base, banned = dict(roots), set()
    while True:
        roots = dict(base)
        while True:
            insns, funcs, extra, tables = discover(d, roots)
            # A compiled program's functions first: they leave few words that could pass for pointers
            more = compiled_functions(d, insns, roots) if d.game.COMPILED else {}
            more = more or pointer_seeds(d, insns, roots, banned)
            if not more and d.game.COMPILED:
                more = pointed_functions(d, insns, roots)
            if not more:
                break
            for a, why in more.items():
                roots.setdefault(a, why)
        covered = covered_words(insns)
        wrong = {int(why.split("@")[1].split()[0], 16) for why in roots.values() if why.startswith("data pointer @")}
        wrong = {off for off in wrong if off < d.code_end and off in covered and
                 not (insns.get(off - 4) and insns[off - 4].mnem == "lda" and insns[off - 4].size == 8)}
        if not wrong:
            break
        banned |= wrong
    roots.update(extra)
    return roots, hdr, insns, funcs, extra, tables


def data_rom(path, game):
    """The data ROM beside the program (romtool.py's data.bin), or None when the search does
    not look into it (game.py, COMPILED)."""
    data = os.path.join(os.path.dirname(path), "data.bin")
    return data if game.COMPILED and os.path.exists(data) else None


def load_program(path, game):
    data = data_rom(path, game)
    return Program(open(path, "rb").read(), game, open(data, "rb").read() if data else b"")


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if not argv:
        raise SystemExit(__doc__)
    game = game_file.load(argv[0])
    path = argv[1] if len(argv) > 1 else "data/program.bin"
    outdir = argv[2] if len(argv) > 2 else "out"
    d = load_program(path, game)
    roots, hdr, insns, funcs, extra, tables = full_discovery(d)
    os.makedirs(outdir, exist_ok=True)

    valid = [i for i in insns.values() if i.mnem]
    bad = sorted(a for a, i in insns.items() if i.mnem is None)
    indirect = sorted(a for a, i in insns.items() if i.indirect)
    by_kind = Counter("%s %s" % (insns[a].mnem, insns[a].ops[0]) for a in indirect)
    mnems = Counter(i.mnem for i in valid)
    hw = Counter()
    for i in valid:
        if i.mnem == "lda" and i.f.get("mode") in (0, 12):
            name = region_of(i.f["disp"], game.BOARD)
            if name and name != "program ROM":
                hw[name] += 1

    with open(os.path.join(outdir, "listing.asm"), "w") as f:
        for a in sorted(insns):
            if a in funcs:
                f.write("\n; ---- fn_%08x %s\n" % (a, roots.get(a, "")))
            i = insns[a]
            f.write("%08x  %08x  %s\n" % (a, i.word, i.text()))
    with open(os.path.join(outdir, "functions.txt"), "w") as f:
        for a in sorted(funcs):
            f.write("%08x %s\n" % (a, roots.get(a, "")))

    lines = [
        "SAT 0x%(sat)08x  PRCB 0x%(prcb)08x  start 0x%(start)08x  "
        "interrupt table 0x%(int_tab)08x  system procedures 0x%(sysproc)08x" % hdr,
        "seeds: %d (%s; %d data pointers, %d seen at run time)" % (
            len(roots), ", ".join("0x%x %s" % kv for kv in sorted(roots.items())
                                  if not kv[1].startswith(("data pointer", "seen at"))),
            sum(1 for w in roots.values() if w.startswith("data pointer")),
            sum(1 for w in roots.values() if w.startswith("seen at"))),
        "reachable instructions: %d (%d bytes), functions: %d" % (
            len(valid), sum(i.size for i in valid), len(funcs)),
        "invalid words reached: %d %s" % (len(bad), " ".join("0x%x" % a for a in bad[:20])),
        "indirect jumps/calls (to resolve): %d: %s" % (
            len(indirect), ", ".join("%s x%d" % kv for kv in by_kind.most_common(12))),
        "pointer tables followed: %d (%d entries): %s" % (
            len(tables), sum(len(e) for _, e in tables.values()),
            ", ".join("0x%x@0x%x x%d" % (b, a, len(e)) for a, (b, e) in sorted(tables.items())[:12])),
        "hardware regions referenced by lda constants: " +
        ", ".join("%s %d" % kv for kv in hw.most_common()),
        "top mnemonics: " + ", ".join("%s %d" % kv for kv in mnems.most_common(25)),
    ]
    with open(os.path.join(outdir, "report.txt"), "w") as f:
        f.write("\n".join(lines) + "\n")
    print("\n".join(lines))


if __name__ == "__main__":
    main()
