"""The Model 3 tools (tools/model3/) on a made-up game: no ROM involved.

- romtool interleaves and byte-swaps a region's chips as the game's file
  says, finds them by CRC, and names what a set lacks;
- analyze and recomp find a small program's functions from the boot code's
  copy and put the game's hooks where its file says;
- a game's tools/nico_tools.py runs them from the engine's archive, as a
  game's build does, and from NICOENGINE_DIR.

Usage: python tests/model3_tools_test.py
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
TOOLS = os.path.join(ENGINE, "tools", "model3")
sys.path.insert(0, TOOLS)
import analyze  # noqa: E402
import game as game_file  # noqa: E402
import recomp  # noqa: E402
import romtool  # noqa: E402

failures = []


def check(ok, what):
    print(("ok   " if ok else "FAIL ") + what)
    if not ok:
        failures.append(what)


# ---- A made-up program: 8 MB of CROM, its first 2 MB copied to RAM 0 ----
CROM_BASE = 0xFF800000


def ppc_b(src, dst, link=False):
    return 0x48000000 | ((dst - src) & 0x03FFFFFC) | (1 if link else 0)


def program():
    rom = bytearray(8 * 1024 * 1024)

    def put(addr, *words):
        off = addr - CROM_BASE if addr >= CROM_BASE else addr   # RAM 0.. is CROM 0.. (copied)
        for i, w in enumerate(words):
            struct.pack_into(">I", rom, off + 4 * i, w)
    # Reset vector: jump to RAM 0x100 (absolute branch, ba 0x100)
    put(0xFFF00100, 0x48000102)
    # 0x100: bl 0x200; then a loop back to 0x104 waiting (b 0x104 from 0x108)
    put(0x100, ppc_b(0x100, 0x200, link=True), 0x60000000, ppc_b(0x108, 0x104))
    # 0x200: li r3,5 ; mullw r4,r3,r3 ; blr
    put(0x200, 0x38600005, 0x7C8319D6, 0x4E800020)
    return bytes(rom)


GAME = dict(
    NAME="Made Up", SET="madeup",
    REGIONS={"crom": dict(stride=1, chunk=1, swap=False, files=[("chip.1", 0, 0)])},
    IDLE_LOOPS={0x108},
    AFTER={0x204: lambda i: f"c.r[{i.d}] = rt_after(c.r[{i.d}]);"},
    BEFORE={0x200: "rt_before();"},
    ON_ENTRY={0x200: "if (rt_skip()) return;"},
    WRAP={0x200: ("uint32_t keep = c.r[3];", "rt_wrapped(keep);")},
)


def test_recomp():
    game = game_file.from_values(GAME)
    mem = analyze.Memory(program(), game)
    check(mem.copies == [(CROM_BASE, 0, 0x200000)], "the boot code's copy (BOOT_COPIES' default)")
    d = analyze.discover(mem)
    check({0x100, 0x200} <= d["entries"], "the functions reached from the reset vector")
    with tempfile.TemporaryDirectory() as tmp:
        rom = os.path.join(tmp, "crom.bin")
        open(rom, "wb").write(program())
        gamefile = os.path.join(tmp, "model3_game.py")
        open(gamefile, "w").write(
            'NAME = "Made Up"\nSET = "madeup"\n'
            'REGIONS = {"crom": dict(stride=1, chunk=1, swap=False, files=[("chip.1", 0, 0)])}\n'
            "IDLE_LOOPS = {0x108}\n"
            'AFTER = {0x204: lambda i: f"c.r[{i.d}] = rt_after(c.r[{i.d}]);"}\n'
            'BEFORE = {0x200: "rt_before();"}\n'
            'ON_ENTRY = {0x200: "if (rt_skip()) return;"}\n'
            'WRAP = {0x200: ("uint32_t keep = c.r[3];", "rt_wrapped(keep);")}\n')
        out = os.path.join(tmp, "gen")
        recomp.main([gamefile, rom, out])
        code = "".join(open(os.path.join(out, f)).read() for f in sorted(os.listdir(out)) if f.endswith(".cpp"))
        check("IDLE(0x00000108)" in code, "IDLE_LOOPS: the back branch waits for the next event")
        check("c.r[4] = rt_after(c.r[4]);" in code, "AFTER: a function of the instruction's fields (rD of mullw)")
        body = code[code.index("/* 00000200"):code.index("/* 00000204")].splitlines()
        check(len(body) > 2 and body[1].strip() == "rt_before();", "BEFORE: ahead of its instruction's code")
        check("static void fn_00000200_body(Ctx& c);" in code and "rt_wrapped(keep);" in code,
              "WRAP: the function as a body of its own, with code around it")
        check(code.index("ENTER(0x00000200);") < code.index("if (rt_skip()) return;"), "ON_ENTRY: after ENTER")
        files = open(os.path.join(out, "files.cmake")).read()
        check("${GEN_DIR}/table.cpp" in files and "fns.h" in os.listdir(out), "files.cmake, fns.h and the table")


def test_game_file():
    try:
        game_file.from_values(dict(GAME, AIM_MULS={}))
        check(False, "a key the tools do not know is refused")
    except SystemExit as e:
        check("AIM_MULS" in str(e), "a key the tools do not know is refused")
    try:
        game_file.from_values({"NAME": "x", "SET": "x"})
        check(False, "a file without REGIONS is refused")
    except SystemExit as e:
        check("REGIONS" in str(e), "a file without REGIONS is refused")
    g = game_file.from_values(GAME)
    check(g.SET_LABEL == "madeup.zip" and g.CROM_BASE == 0xFF800000, "the defaults")


# ---- The ROM tool ----
def test_romtool():
    a, b = bytes(range(0, 8)), bytes(range(100, 108))
    chips = [("a.1", zlib.crc32(a), 0), ("b.2", zlib.crc32(b), 2)]
    g = game_file.from_values(dict(NAME="Made Up", SET="madeup",
                                   REGIONS={"crom": dict(stride=4, chunk=2, swap=True, files=chips)}))
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w") as z:
        z.writestr("renamed_a", a)
        z.writestr("renamed_b", b)
    buf.seek(0)
    zf = zipfile.ZipFile(buf)
    by_crc = romtool.load_by_crc(zf)
    romtool.check_set(g, zf, by_crc)
    out = romtool.build_region(zf, by_crc, g.REGIONS["crom"])
    # each chip byte-swapped in 16-bit words, then a's words and b's alternate
    want = bytes([1, 0, 101, 100, 3, 2, 103, 102, 5, 4, 105, 104, 7, 6, 107, 106])
    check(out == want, "interleaved by stride and chunk, byte-swapped, found by CRC")
    buf2 = io.BytesIO()
    with zipfile.ZipFile(buf2, "w") as z:
        z.writestr("renamed_a", a)
    buf2.seek(0)
    zf2 = zipfile.ZipFile(buf2)
    try:
        romtool.check_set(g, zf2, romtool.load_by_crc(zf2))
        check(False, "a set without a chip is refused")
    except SystemExit as e:
        check("b.2" in str(e) and "madeup.zip" in str(e), "a set without a chip is refused, naming it")


# ---- A game's tools/nico_tools.py ----
def test_in_game():
    with tempfile.TemporaryDirectory() as tmp:
        tools = os.path.join(tmp, "tools")
        os.makedirs(tools)
        for f in os.listdir(os.path.join(TOOLS, "in_game")):
            open(os.path.join(tools, f), "w").write(open(os.path.join(TOOLS, "in_game", f)).read())
        open(os.path.join(tools, "model3_game.py"), "w").write(
            'NAME = "Made Up"\nSET = "madeup"\n'
            'REGIONS = {"crom": dict(stride=1, chunk=1, swap=False, files=[("chip.1", 0, 0)])}\n')
        os.makedirs(os.path.join(tmp, "data"))
        open(os.path.join(tmp, "data", "crom.bin"), "wb").write(program())
        # The engine as the game's build downloads it: an archive with a folder on top
        os.makedirs(os.path.join(tmp, "third_party", "downloads"))
        archive = os.path.join(tmp, "third_party", "downloads", "NicoEngine-abc.zip")
        with zipfile.ZipFile(archive, "w") as z:
            for f in sorted(os.listdir(TOOLS)):
                if f.endswith(".py"):
                    z.write(os.path.join(TOOLS, f), f"NicoEngine-abc/tools/model3/{f}")
        open(os.path.join(tmp, "third_party", "deps.txt"), "w").write(
            "# the engine\nNicoEngine NicoEngine-abc.zip https://example.invalid/abc.zip 00\n")
        env = dict(os.environ)
        env.pop("NICOENGINE_DIR", None)
        r = subprocess.run([sys.executable, os.path.join("tools", "recomp.py"), "data/crom.bin", "build/gen"],
                           cwd=tmp, env=env, capture_output=True, text=True)
        check(r.returncode == 0 and os.path.exists(os.path.join(tmp, "build", "gen", "fns.h")),
              "tools/recomp.py runs the engine's from the archive it pins" + ("" if r.returncode == 0 else ": " + r.stderr[-400:]))
        env["NICOENGINE_DIR"] = ENGINE
        r = subprocess.run([sys.executable, os.path.join("tools", "recomp.py"), "data/crom.bin", "build/gen2"],
                           cwd=tmp, env=env, capture_output=True, text=True)
        check(r.returncode == 0 and os.path.exists(os.path.join(tmp, "build", "gen2", "fns.h")),
              "and from NICOENGINE_DIR" + ("" if r.returncode == 0 else ": " + r.stderr[-400:]))


if __name__ == "__main__":
    test_game_file()
    test_romtool()
    test_recomp()
    test_in_game()
    if failures:
        raise SystemExit(f"{len(failures)} failed")
    print("all passed")
