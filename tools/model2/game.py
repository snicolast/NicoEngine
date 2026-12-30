"""What a Model 2 game tells the engine's tools about itself.

The engine's ROM tool, analyser and recompilers (this folder) are the same
for every Model 2 game whose geometry processor is the TGP: the original
Model 2 and the 2A. What changes from one game to another lives in the game's
own repository, in one Python file (by convention `tools/model2_game.py`),
which these tools read with load(). Nothing in that file is taken from a ROM
but chip names, CRCs and addresses.

What the file may set (everything but NAME, SET and the ROM's REGIONS has a
default):

Identity
  NAME           the game's name, for messages
  SET            its ROM set's name, as MAME calls it
  SET_LABEL      how the zip is named to the player (default: SET + ".zip")
  BOARD          "original" or "2a" (default): the memory map analyze.py's
                 report names addresses with

The ROM (romtool.py)
  REGIONS        {region: dict(stride, chunk, swap, files=[(chip, crc32, offset)])}:
                 the chips of each region and how they interleave: stride 4,
                 chunk 2 is two 16-bit chips making a 32-bit word (low half at
                 +0, high half at +2; the i960 is little-endian). swap swaps
                 the bytes of each 16-bit word (the 68000 is big-endian). Each
                 region becomes data/<region>.bin. "program" is the i960's.
                 The tables every board of the family has on its CPU board
                 (CPU_BOARD below) are added by themselves
  MIRRORS        {region: (source offset, length, [destination offsets])}:
                 parts of a region the board shows again further on
  NOTES          {chip: what it is}, said when a set lacks that chip
  OTHER_SETS     {"what it is": {crc32 of its program chips}}: other sets of
                 the game that are a different program, recognised to say so

The i960 program (analyze.py, recomp.py)
  CODE_START     no code pointer is looked for below it (default 0x1000: the
                 boot's tables)
  CODE_END       where the code ends and the program's data begins (default:
                 none said, the whole program is taken as code, and fewer
                 functions are found through pointers in data)
  INLINE_TEXT    routines called with `balx X, r14` that read a text placed
                 right after the call and return past it: words until one
                 whose top byte is 0. The code after such a call is not the
                 next word
  INLINE_TEXT_TAIL  an address inside them that other entries of theirs run
                 into: those are recognised by it
  COMPILED       True when the program is a C compiler's (default False): its
                 functions start at multiples of 16, with zeros after the one
                 before, and it keeps pointers to them in the data ROM too.
                 Every such address that is not inside another function is
                 taken as one, so those reached only through a pointer are
                 found without running the game
  TASK_STEP      where in a task's record its next step (a code address) is
                 stored: `lda HANDLER, rN; st rN, TASK_STEP(task)` makes
                 HANDLER a function (default 0xC; None: no such records)
  BEFORE         {address: C++}: the game's hooks, C++ put before that
                 instruction. What it calls is declared by the runtime the
                 game links (its i960_rt.h)

The other processors
  TGP_PROGRAM    (offset, words): where in the i960's program is the one it
                 uploads to the geometry processor (recomp_tgp.py)
  SOUND_BASE     where the sound board maps its 68000's program
                 (recomp_m68k.py; default 0x600000, the board with the SCSP)

Two files beside it, if they are there, add entry points seen by running the
game, one hexadecimal address a line: `seeds.txt` (the i960's program) and
`seeds_m68k.txt` (the sound's).
"""
import importlib.util
import os

DEFAULTS = dict(
    SET_LABEL=None,
    BOARD="2a",
    MIRRORS={},
    NOTES={},
    OTHER_SETS={},
    CODE_START=0x1000,
    CODE_END=None,
    COMPILED=False,
    INLINE_TEXT=set(),
    INLINE_TEXT_TAIL=None,
    TASK_STEP=0xC,
    BEFORE={},
    TGP_PROGRAM=None,
    SOUND_BASE=0x600000,
)
REQUIRED = ("NAME", "SET", "REGIONS")
BOARDS = ("original", "2a")

# The CPU board's own chips, the same in every set (MAME model2.cpp, MODEL2_CPU_BOARD)
CPU_BOARD = {
    # the TGP's tables: sine and cosine, arc tangent
    "tgp_tables": dict(stride=4, chunk=2, swap=False, files=[
        ("opr-14742a.45", 0x90C6B117, 0x00000), ("opr-14743a.46", 0xAE7F446B, 0x00002)]),
    # 1/x at 0x00000, 1/sqrt(x) at 0x40000
    "math_tables": dict(stride=4, chunk=2, swap=False, files=[
        ("opr-14744.58", 0x730EA9E0, 0x00000), ("opr-14745.59", 0x4C934D96, 0x00002),
        ("opr-14746.62", 0x2A266CBD, 0x40000), ("opr-14747.63", 0xA4AD5E19, 0x40002)]),
}


class Game:
    """The game's file, with every default filled in. `folder` is where the
    file is, for the files that sit beside it (seeds.txt); `path` the file."""

    def __init__(self, values, folder, path=None):
        for key in REQUIRED:
            if key not in values:
                raise SystemExit(f"model2 tools: the game's file does not say {key}")
        unknown = sorted(k for k in values if k.isupper() and k not in DEFAULTS and k not in REQUIRED)
        if unknown:
            raise SystemExit(f"model2 tools: the game's file sets {', '.join(unknown)}, "
                             "which these tools do not know (tools/model2/game.py)")
        for key, value in DEFAULTS.items():
            setattr(self, key, values.get(key, value))
        for key in REQUIRED:
            setattr(self, key, values[key])
        if "program" not in self.REGIONS:
            raise SystemExit('model2 tools: the game\'s REGIONS have no "program", the i960\'s')
        if self.BOARD not in BOARDS:
            raise SystemExit(f"model2 tools: the game's BOARD is {self.BOARD!r}: it is one of {', '.join(BOARDS)}")
        self.REGIONS = {**CPU_BOARD, **self.REGIONS}
        if self.SET_LABEL is None:
            self.SET_LABEL = self.SET + ".zip"
        self.folder = folder
        self.path = path

    def beside(self, name):
        """A file that may sit beside the game's file."""
        return os.path.join(self.folder, name)


def load(path):
    """The game's file (tools/model2_game.py) as a Game."""
    path = os.path.abspath(path)
    if not os.path.exists(path):
        raise SystemExit(f"model2 tools: no game file at {path}")
    spec = importlib.util.spec_from_file_location("model2_game", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    values = {k: v for k, v in vars(module).items() if k.isupper()}
    return Game(values, os.path.dirname(path), path)


def from_values(values, folder="."):
    """A Game from a dict (the tools' tests)."""
    return Game(dict(values), folder)
