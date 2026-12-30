"""The Model 2 tools (tools/model2/) on a made-up game: no ROM involved.

- romtool interleaves a region's chips, fills the parts the board mirrors and
  adds the CPU board's own tables to what the game's file asks for;
- analyze and recomp find a small i960 program's functions (calls, a task's
  next step, a pointer table, a pointer in the data area, code after a text
  placed behind its call; in a compiler's program, those only a pointer in the
  data ROM reaches, without taking a block of a function for one) and put the
  game's hooks where its file says;
- recomp_tgp translates a geometry program from where the file says it is;
- recomp_m68k translates a sound program, if it is given the two programs and
  the source that a build makes with Musashi;
- a game's tools/nico_tools.py runs them from the engine's archive, as a
  game's build does, and from NICOENGINE_DIR.

Usage: python tests/model2_tools_test.py [m68k_dasm m68k_ops m68kops.c]
"""
import io
import os
import struct
import subprocess
import sys
import tempfile
import zipfile
import zlib

ENGINE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOOLS = os.path.join(ENGINE, "tools", "model2")
sys.path.insert(0, TOOLS)
import analyze  # noqa: E402
import game as game_file  # noqa: E402
import recomp  # noqa: E402
import recomp_m68k  # noqa: E402
import recomp_tgp  # noqa: E402
import romtool  # noqa: E402

failures = []


def check(ok, what):
    print(("ok   " if ok else "FAIL ") + what)
    if not ok:
        failures.append(what)


# ---- A made-up i960 program ----
R4, R14, G0, G1, G13, G14 = 4, 14, 16, 17, 29, 30
RET = 0x0A000000


def ctrl(op, src, dst):                      # b 0x08, call 0x09
    return op << 24 | ((dst - src) & 0x00FFFFFC)


def mem(op, reg, disp):                      # an address in a second word: lda 0x8c, balx 0x85
    return [op << 24 | reg << 19 | 12 << 10, disp]


def mem_reg(op, reg, base):                  # through a register: ld 0x90, bx 0x84, callx 0x86
    return op << 24 | reg << 19 | base << 14 | 4 << 10


def addo(a, b, dst):
    return 0x59 << 24 | dst << 19 | b << 14 | a


BOOT, CALLED, STEP, TEXT_ROUTINE, FROM_TABLE, FROM_TABLE_2, FROM_DATA, STEP_FN = (
    0x1000, 0x1100, 0x1204, 0x1300, 0x1400, 0x1480, 0x1504, 0x1580)
NEXT_FN, BEHIND_TEXT = 0x1110, 0x1130        # reached by nothing but a pointer in the data ROM
IN_ROM_TABLE, OVERWRITTEN = 0x1540, 0x1550   # in a table of the data ROM; loaded, and then written over
BLOCKS, BLOCK, BACK_HERE, LEAF = 0x1600, 0x1610, 0x1620, 0x1630     # a function nothing reaches, two of its blocks
CODE_END, TABLE, TGP_AT = 0x2000, 0x2000, 0x2200
TEXT = b"SCORE\0\0\0"
TGP_WORDS = [0x00000000, 0x7C000000, 0x7C000000, 0xFC000001]


def program():
    rom = bytearray(0x3000)

    def put(addr, *words):
        struct.pack_into("<%dI" % len(words), rom, addr, *words)
    # What the i960 reads at reset: SAT, PRCB, first instruction. The interrupt table is at
    # 0x400 (PRCB+20) and the system procedures' at 0x900 (SAT+152)
    put(0, 0x100, 0x300, 0, BOOT)
    put(0x300 + 20, 0x400)
    put(0x100 + 152, 0x900)
    a = BOOT
    code = [ctrl(0x09, a, CALLED)]                                       # call CALLED
    code += mem(0x8C, R4, STEP) + [0x92 << 24 | R4 << 19 | G13 << 14 | 1 << 13 | 0xC]   # lda STEP, r4; st r4, 0xc(g13)
    code += mem(0x85, R14, TEXT_ROUTINE) + list(struct.unpack("<2I", TEXT))   # balx TEXT_ROUTINE, r14, and its text
    after_text = a + 4 * len(code)
    code += [0x90 << 24 | G1 << 19 | 14 << 10 | 2 << 7 | G0, TABLE]      # ld TABLE[g0*4], g1
    code += [mem_reg(0x86, 0, G1)]                                       # callx (g1)
    code += [ctrl(0x08, a + 4 * len(code), after_text)]                  # b after_text
    put(a, *code)
    put(CALLED, addo(3, 4, 5), RET)
    put(NEXT_FN, addo(8, 8, 8), RET)                                     # after CALLED's end, and zeros
    rom[NEXT_FN + 16:NEXT_FN + 32] = b"GAME OVER".ljust(16, b"\0")
    put(BEHIND_TEXT, addo(9, 9, 9), RET)
    put(STEP - 4, 0x00000001, addo(4, 4, 4), RET)                        # behind a word that is no code
    put(TEXT_ROUTINE, mem_reg(0x90, G0, R14), addo(R14, R14, R14), mem_reg(0x84, 0, R14))
    put(FROM_TABLE, 0x90 << 24 | G1 << 19 | 14 << 10 | 2 << 7 | G0, 0x02000010,      # ld 0x2000010[g0*4], g1
        mem_reg(0x86, 0, G1), RET)                                       # callx (g1)
    put(FROM_TABLE_2, *mem(0x8C, G1, OVERWRITTEN), *mem(0x98, G0, TABLE),    # lda OVERWRITTEN, g1; ldl TABLE, g0
        mem_reg(0x86, 0, G1), RET)                                       # callx (g1): another g1
    put(IN_ROM_TABLE, addo(1, 1, 1), RET)
    put(OVERWRITTEN, addo(2, 2, 2), RET)
    put(BLOCKS - 4, RET, ctrl(0x12, BLOCKS, BLOCK), addo(1, 1, 1), addo(1, 1, 1), RET)     # be BLOCK
    put(BLOCK, addo(2, 2, 2), *mem(0x8C, G14, BACK_HERE), ctrl(0x08, BLOCK + 12, LEAF))   # lda BACK_HERE, g14; b LEAF
    put(BACK_HERE, addo(3, 3, 3), RET)
    put(LEAF, addo(4, 4, 4), mem_reg(0x84, 0, G14))                      # bx (g14)
    put(FROM_DATA - 4, RET, addo(7, 7, 7), RET)                          # behind another function's end
    put(TABLE, FROM_TABLE, FROM_TABLE_2, 0)
    put(TABLE + 0x100, FROM_DATA)
    put(TGP_AT, *TGP_WORDS)
    return bytes(rom), after_text


GAME = dict(
    NAME="Made Up", SET="madeup",
    REGIONS={"program": dict(stride=4, chunk=2, swap=False, files=[("chip.1", 0, 0)])},
    CODE_END=CODE_END,
    INLINE_TEXT={TEXT_ROUTINE},
    BEFORE={CALLED: "rt_before(c);"},
    TGP_PROGRAM=(TGP_AT, len(TGP_WORDS)),
)


def game_source():
    return "".join(f"{k} = {v!r}\n" for k, v in GAME.items())


def discovered(data=b"", **changes):
    d = analyze.Program(program()[0], game_file.from_values(dict(GAME, **changes)), data)
    _, _, insns, funcs, _, _ = analyze.full_discovery(d)
    return insns, funcs, d


def test_analyze():
    after_text = program()[1]
    insns, funcs, _ = discovered()
    check({BOOT, CALLED, TEXT_ROUTINE} <= funcs, "the functions called from the reset's first instruction")
    check({FROM_TABLE, FROM_TABLE_2} <= funcs, "a table of code pointers: every entry")
    check(STEP in funcs, "TASK_STEP: a task's next step is a function, even behind data")
    check(FROM_DATA in funcs, "a code pointer in the data area")
    check(after_text in insns and after_text - 4 not in insns and after_text - 8 not in insns,
          "INLINE_TEXT: the code goes on after the text, which is not code")
    check(all(i.mnem for i in insns.values()), "nothing reached that is not an instruction")
    check(STEP not in discovered(TASK_STEP=None)[1], "without TASK_STEP that step is not found")
    insns, _, d = discovered(INLINE_TEXT=set(), INLINE_TEXT_TAIL=TEXT_ROUTINE + 4)
    check(after_text in insns and after_text - 4 not in insns and TEXT_ROUTINE in d.inline_text,
          "INLINE_TEXT_TAIL: a routine that runs into it is recognised")
    check(d.game.INLINE_TEXT == set(), "and what the search learns does not change what the game's file said")
    check(not {NEXT_FN, BEHIND_TEXT} & funcs, "a function nothing reaches is not found")
    funcs = discovered(COMPILED=True)[1]
    check(NEXT_FN in funcs and BEHIND_TEXT not in funcs, "COMPILED: it is, at the next multiple of 16")
    funcs = discovered(struct.pack("<2I", 0x12345678, BEHIND_TEXT), COMPILED=True)[1]
    check({NEXT_FN, BEHIND_TEXT} <= funcs, "and one behind a text, through a pointer in the data ROM")
    insns, funcs, _ = discovered(COMPILED=True)
    check(BLOCKS in funcs and BLOCK in insns and BLOCK not in funcs,
          "but not a block of a function that starts at one")
    check(IN_ROM_TABLE not in discovered()[1] and
          IN_ROM_TABLE in discovered(struct.pack("<6I", 0, 0, 0, 0, IN_ROM_TABLE, 0))[1],
          "a table of code pointers in the data ROM")
    check(OVERWRITTEN not in discovered()[1], "a register that a longer load wrote over is not the constant it was")
    check(analyze.region_of(0x230000, "2a") == "RAM (2A-CRX)" and
          analyze.region_of(0x230000, "original") == "program ROM (again)", "BOARD: each board's memory map")


def test_recomp():
    with tempfile.TemporaryDirectory() as tmp:
        rom, gamefile, out = (os.path.join(tmp, n) for n in ("program.bin", "model2_game.py", "gen"))
        open(rom, "wb").write(program()[0])
        open(gamefile, "w").write(game_source())
        recomp.main([gamefile, rom, out])

        def read(name):
            return open(os.path.join(out, name)).read()
        code = "".join(read(f) for f in sorted(os.listdir(out)) if f.endswith(".cpp"))
        body = code[code.index("void fn_%08x(Ctx& c) {" % CALLED):].splitlines()
        check(body[2].strip() == "rt_before(c);" and "I(0x%x);" % CALLED in body[3],
              "BEFORE: ahead of its instruction's code")
        check("${GEN_DIR}/gen_table.cpp" in read("files.cmake") and "fn_%08x" % STEP in read("gen_decls.h"),
              "files.cmake, gen_decls.h and the table")

        def runs_again():
            os.remove(os.path.join(out, "gen_table.cpp"))
            recomp.main([gamefile, rom, out])
            return os.path.exists(os.path.join(out, "gen_table.cpp"))
        check(not runs_again(), "nothing is generated again when nothing changed")
        open(os.path.join(out, "gen_table.cpp"), "w").close()
        open(gamefile, "a").write("# a change\n")
        check(runs_again(), "but it is when the game's file changed")
        open(os.path.join(tmp, "seeds.txt"), "w").write("%x   # seen in a game\n" % STEP_FN)
        check(runs_again(), "and when its seeds.txt did")

        def blocks(image):                  # BLOCKS' code, in a compiler's program
            open(rom, "wb").write(image)
            open(gamefile, "w").write(game_source() + "COMPILED = True\n")
            recomp.main([gamefile, rom, out])
            code = "".join(read(f) for f in sorted(os.listdir(out)) if f.endswith(".cpp"))
            return code[code.index("void fn_%08x(Ctx& c) {" % BLOCKS):].split("\n}")[0]
        image, label = bytearray(program()[0]), "L_%08x:" % BACK_HERE
        body = blocks(image)
        check(label in body and "case 0x%xu: goto L_%08x;" % (BACK_HERE, BACK_HERE) in body,
              "a leaf entered by hand comes back into the function it left")
        struct.pack_into("<I", image, NEXT_FN, ctrl(0x09, NEXT_FN, BACK_HERE))
        body = blocks(image)
        check(label not in body and "case 0x%xu: fn_%08x(c); return;" % (BACK_HERE, BACK_HERE) in body,
              "or goes on in the one that starts there, if something calls it")


def test_tgp():
    with tempfile.TemporaryDirectory() as tmp:
        rom, gamefile, out = (os.path.join(tmp, n) for n in ("program.bin", "model2_game.py", "gen"))
        open(rom, "wb").write(program()[0])
        open(gamefile, "w").write(game_source())
        recomp_tgp.main([gamefile, rom, out])
        text = open(os.path.join(out, "tgp_gen.cpp")).read()
        check("static const uint32_t tgp_words[4]" in text and "0x7c000000" in text and "L_003:" in text,
              "TGP_PROGRAM: every word of the geometry program, from where the file says")


# ---- A made-up sound program ----
def test_m68k(dasm, ops, opsfile):
    rom = bytearray(0x800)
    base = 0x600000
    struct.pack_into(">2I", rom, 0, 0x1000, base + 0x400)
    # moveq #1,d0; bsr.s +4 (0x408); bra.s 0x402; nop (nobody gets there); addq.l #1,d0; rts
    struct.pack_into(">6H", rom, 0x400, 0x7001, 0x6104, 0x60FC, 0x4E71, 0x5280, 0x4E75)
    with tempfile.TemporaryDirectory() as tmp:
        path, gamefile, out = (os.path.join(tmp, n) for n in ("sound_program.bin", "model2_game.py", "gen"))
        open(path, "wb").write(rom)
        open(gamefile, "w").write(game_source())
        recomp_m68k.main([gamefile, path, out, dasm, ops, opsfile])
        listing = [line.split()[0] for line in open(os.path.join(out, "listing.txt"))]
        check(listing == ["600400", "600402", "600404", "600408", "60040a"],
              "the sound program: what is reached from its reset vector, and nothing else")
        text = open(os.path.join(out, "m68k_gen.c")).read()
        check("#define ROM_BASE 0x600000u" in text and "OP g_moveq_32(const uint ir)" in text and
              "if (REG_PC == 0x600408) goto L_600408;" in text, "with Musashi's handlers and its calls as gotos")
        open(os.path.join(tmp, "seeds_m68k.txt"), "w").write("600406\n")
        recomp_m68k.main([gamefile, path, out, dasm, ops, opsfile])
        check("600406" in open(os.path.join(out, "listing.txt")).read(), "and the entries of seeds_m68k.txt")


def test_game_file():
    def refusal(values):
        try:
            game_file.from_values(values)
        except SystemExit as e:
            return str(e)
        return ""
    check("HOOKS" in refusal(dict(GAME, HOOKS={})), "a key the tools do not know is refused")
    check("REGIONS" in refusal({"NAME": "x", "SET": "x"}), "a file without REGIONS is refused")
    check("program" in refusal(dict(GAME, REGIONS={"data": {}})), "REGIONS without the i960's program too")
    check("2b" in refusal(dict(GAME, BOARD="2b")), "and a board these tools are not for")
    g = game_file.from_values(GAME)
    check(g.SET_LABEL == "madeup.zip" and g.TASK_STEP == 0xC and g.SOUND_BASE == 0x600000, "the defaults")


# ---- The ROM tool ----
def test_romtool():
    a, b, c = bytes(range(0, 8)), bytes(range(100, 108)), bytes(range(200, 204))

    def chip(name, data, at):
        return name, zlib.crc32(data), at
    kept, game_file.CPU_BOARD = game_file.CPU_BOARD, {
        "tgp_tables": dict(stride=1, chunk=1, swap=False, files=[chip("shared.45", c, 0)])}
    try:
        with tempfile.TemporaryDirectory() as tmp:
            gamefile, out = os.path.join(tmp, "model2_game.py"), os.path.join(tmp, "data")
            regions = {"program": dict(stride=4, chunk=2, swap=False, files=[chip("a.1", a, 0), chip("b.2", b, 2)]),
                       "sound_program": dict(stride=1, chunk=1, swap=True, files=[chip("a.1", a, 0)])}
            open(gamefile, "w").write(f'NAME = "Made Up"\nSET = "madeup"\nREGIONS = {regions!r}\n'
                                      'MIRRORS = {"sound_program": (4, 4, [8, 16])}\n')

            def rom(name, **chips):
                buf = io.BytesIO()
                with zipfile.ZipFile(buf, "w") as z:
                    for n, data in chips.items():
                        z.writestr(n, data)
                open(os.path.join(tmp, name), "wb").write(buf.getvalue())
                return os.path.join(tmp, name)
            whole = rom("whole.zip", renamed_a=a, renamed_b=b, renamed_c=c)
            romtool.main([gamefile, whole, out])

            def region(name):
                return open(os.path.join(out, name + ".bin"), "rb").read()
            check(region("program") == bytes([0, 1, 100, 101, 2, 3, 102, 103, 4, 5, 104, 105, 6, 7, 106, 107]),
                  "interleaved by stride and chunk, found by CRC")
            swapped = bytes([1, 0, 3, 2, 5, 4, 7, 6])
            check(region("sound_program") == swapped + swapped[4:] + bytes(4) + swapped[4:],
                  "MIRRORS: a part of a region again further on, after the byte swap")
            check(region("tgp_tables") == c, "the CPU board's own tables, without the game's file naming them")
            romtool.main([gamefile, rom("outer.zip", inner=b"", **{"set.zip": open(whole, "rb").read()}),
                          os.path.join(tmp, "data2")])
            check(os.path.exists(os.path.join(tmp, "data2", "program.bin")), "a zip inside a zip is looked into")
            try:
                romtool.main([gamefile, rom("part.zip", renamed_a=a, renamed_c=c), os.path.join(tmp, "data3")])
                said = ""
            except SystemExit as e:
                said = str(e)
            check("b.2" in said and "madeup.zip" in said and not os.path.exists(os.path.join(tmp, "data3")),
                  "a set without a chip is refused before anything is written, naming it")
    finally:
        game_file.CPU_BOARD = kept


# ---- A game's tools/nico_tools.py ----
def test_in_game():
    with tempfile.TemporaryDirectory() as tmp:
        tools = os.path.join(tmp, "tools")
        os.makedirs(tools)
        for f in os.listdir(os.path.join(TOOLS, "in_game")):
            if f.endswith(".py"):
                open(os.path.join(tools, f), "w").write(open(os.path.join(TOOLS, "in_game", f)).read())
        open(os.path.join(tools, "model2_game.py"), "w").write(game_source())
        os.makedirs(os.path.join(tmp, "data"))
        open(os.path.join(tmp, "data", "program.bin"), "wb").write(program()[0])
        # The engine as the game's build downloads it: an archive with a folder on top
        os.makedirs(os.path.join(tmp, "third_party", "downloads"))
        archive = os.path.join(tmp, "third_party", "downloads", "NicoEngine-abc.zip")
        with zipfile.ZipFile(archive, "w") as z:
            for f in sorted(os.listdir(TOOLS)):
                if f.endswith(".py"):
                    z.write(os.path.join(TOOLS, f), f"NicoEngine-abc/tools/model2/{f}")
        open(os.path.join(tmp, "third_party", "deps.txt"), "w").write(
            "# the engine\nNicoEngine NicoEngine-abc.zip https://example.invalid/abc.zip 00\n")

        def run(where, env, tool, *args, makes):
            r = subprocess.run([sys.executable, os.path.join("tools", tool), *args], cwd=tmp, env=env,
                               capture_output=True, text=True)
            ok = r.returncode == 0 and os.path.exists(os.path.join(tmp, *makes.split("/")))
            check(ok, f"tools/{tool} runs the engine's from {where}" + ("" if ok else ": " + r.stderr[-400:]))
        env = dict(os.environ)
        env.pop("NICOENGINE_DIR", None)
        pinned = "the archive it pins"
        run(pinned, env, "recomp.py", "data/program.bin", "build/gen", makes="build/gen/gen_decls.h")
        run(pinned, env, "recomp_tgp.py", "data/program.bin", "build/gen_tgp", makes="build/gen_tgp/tgp_gen.cpp")
        run(pinned, env, "analyze.py", makes="out/report.txt")
        env["NICOENGINE_DIR"] = ENGINE
        run("NICOENGINE_DIR", env, "recomp.py", "data/program.bin", "build/gen2", makes="build/gen2/gen_decls.h")
        same = all(open(os.path.join(tmp, "build", "gen", f), "rb").read() ==
                   open(os.path.join(tmp, "build", "gen2", f), "rb").read()
                   for f in os.listdir(os.path.join(tmp, "build", "gen")))
        check(same, "and both write the same")
        for tool in ("romtool.py", "recomp_m68k.py"):        # without their arguments they say how they are run
            r = subprocess.run([sys.executable, os.path.join("tools", tool)], cwd=tmp, env=env,
                               capture_output=True, text=True)
            check(r.returncode != 0 and "model2_game.py" in r.stderr and "Traceback" not in r.stderr,
                  f"tools/{tool} reaches the engine's")


if __name__ == "__main__":
    test_game_file()
    test_romtool()
    test_analyze()
    test_recomp()
    test_tgp()
    if len(sys.argv) > 3:
        test_m68k(*sys.argv[1:4])
    test_in_game()
    if failures:
        raise SystemExit(f"{len(failures)} failed")
    print("all passed")
