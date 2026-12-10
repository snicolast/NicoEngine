"""What a Model 3 game tells the engine's tools about itself.

The engine's ROM tool, analyser and recompiler (this folder) are the same for
every Model 3 game. What changes from one game to another lives in the game's
own repository, in one Python file (by convention `tools/model3_game.py`),
which these tools read with load(). Nothing in that file is taken from a ROM
but chip names, CRCs and addresses.

What the file may set (everything but NAME, SET and the ROM's REGIONS has a
default, the one most Model 3 games of Step 2.x need):

Identity
  NAME           the game's name, for messages ("Star Wars Trilogy")
  SET            its ROM set's name, as MAME and Supermodel call it ("swtrilgy")
  SET_LABEL      how the zip is named to the player (default: SET + ".zip")

The ROM (romtool.py)
  REGIONS        {region: dict(stride, chunk, swap, files=[(chip, crc32, offset)])}:
                 the chips of each region and how they interleave, as in
                 Supermodel's Games.xml. Each region becomes data/<region>.bin
  NOTES          {chip: what it is}, said when a set lacks that chip
  OTHER_SETS     {"what it is": {crc32 of its CROM chips}}: other sets of the
                 game that are a different program, recognised to say so

The program (analyze.py)
  CROM_BASE      where the fixed CROM ends at the top of the address space
                 (Step 1.x: 0xFFE00000 for 2 MB; Step 2.x: 0xFF800000 for 8 MB)
  BOOT_COPY_TABLE  the boot code's copy table (src-4, dst-4, word count, bank),
                 when the game's boot code copies with one (Step 1.5)
  BOOT_COPIES    [(src, dst, bytes)]: what the boot code copies to RAM when
                 it has no table (Step 2.x: the first 2 MB of the CROM to 0)
  RAM_ENTRY      where the boot code jumps in RAM
  JUMP_TABLE_REACH  how many instructions above a bctr a switch's table is
                 looked for
  DATA_POINTERS  also take words of the RAM image that point to a plausible
                 function start as functions (finds small leaf functions
                 reached only through tables)

The game's hooks (recomp.py), found by reading the game's code; each is
keyed by the address of a PowerPC instruction or function:
  IDLE_LOOPS     back branches of loops that only wait for the next
                 interrupt: they jump to the next event (IDLE) instead of
                 counting time (POLL) while the runtime asks for it
  BEFORE         {address: code(i)}: C++ put before that instruction
  AFTER          {address: code(i)}: C++ put after it
                 code is a string, or a function of the instruction's fields
                 (i.d, i.a, i.b, i.c: the register fields at bits 21, 16, 11
                 and 6; i.word, i.addr) that returns one
  ON_ENTRY       {function: C++}: first lines of that function, after ENTER
  WRAP           {function: (before, after)}: the function runs as a body of
                 its own; `before` is run ahead of it (it may keep registers in
                 locals) and `after` once it returns
  The runtime the game links (its ppc_rt.h) declares what these call.
"""
import importlib.util
import os

DEFAULTS = dict(
    SET_LABEL=None,
    NOTES={},
    OTHER_SETS={},
    CROM_BASE=0xFF800000,
    BOOT_COPY_TABLE=None,
    BOOT_COPIES=[(0xFF800000, 0x00000000, 0x200000)],
    RAM_ENTRY=0x00000100,
    JUMP_TABLE_REACH=64,
    DATA_POINTERS=True,
    IDLE_LOOPS=set(),
    BEFORE={},
    AFTER={},
    ON_ENTRY={},
    WRAP={},
)
REQUIRED = ("NAME", "SET", "REGIONS")


class Game:
    """The game's file, with every default filled in. `folder` is where the
    file is, for the files that sit beside it (extra_entries.txt)."""

    def __init__(self, values, folder):
        for key in REQUIRED:
            if key not in values:
                raise SystemExit(f"model3 tools: the game's file does not say {key}")
        unknown = sorted(k for k in values if k.isupper() and k not in DEFAULTS and k not in REQUIRED)
        if unknown:
            raise SystemExit(f"model3 tools: the game's file sets {', '.join(unknown)}, "
                             "which these tools do not know (tools/model3/game.py)")
        for key, value in DEFAULTS.items():
            setattr(self, key, values.get(key, value))
        for key in REQUIRED:
            setattr(self, key, values[key])
        if self.SET_LABEL is None:
            self.SET_LABEL = self.SET + ".zip"
        if self.BOOT_COPY_TABLE is not None and "BOOT_COPIES" in values:
            raise SystemExit("model3 tools: the game's file says both BOOT_COPY_TABLE and BOOT_COPIES")
        self.folder = folder


def load(path):
    """The game's file (tools/model3_game.py) as a Game."""
    path = os.path.abspath(path)
    if not os.path.exists(path):
        raise SystemExit(f"model3 tools: no game file at {path}")
    spec = importlib.util.spec_from_file_location("model3_game", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    values = {k: v for k, v in vars(module).items() if k.isupper()}
    return Game(values, os.path.dirname(path))


def from_values(values, folder="."):
    """A Game from a dict (the tools' tests)."""
    return Game(dict(values), folder)
