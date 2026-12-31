# The Model 2 tools

What the [Model 3 tools](MODEL3_TOOLS.md) are for that board, for Model 2:
they turn the player's own ROM into C++. A Model 2 has three programs to
translate: the i960's (the game), the one the i960 uploads to the geometry
processor (the TGP, an MB86234), and the sound board's 68000's. The scripts
that do it were written for the first Model 2 game and are the engine's now,
in [`tools/model2/`](../tools/model2/); what is a game's own is in one file of
its own.

They are the first piece of the Model 2 kit. What they make runs on the second,
the board and its sound ([MODEL2_BOARD.md](MODEL2_BOARD.md)), and the third
reads what is on screen ([MODEL2_SCENE.md](MODEL2_SCENE.md)) and a stage as
one map ([MODEL2_WORLD.md](MODEL2_WORLD.md)), so that a new port starts with
its recompiled program and its own hooks alone.

## Which boards

The original Model 2 and the 2A, whose geometry processor is the TGP. The 2B
and the 2C have other processors for it (SHARC, TGPx4) and are not covered.

| | Original | 2A |
| --- | --- | --- |
| ROM regions, i960, TGP | yes | yes |
| Sound program | not yet: its sound board is Model 1's, with other chips and another memory map | yes: the board with the SCSP |
| The program ROM the board shows again at 0x220000 | not yet: code reached through that window is not followed | it is RAM there |

## What is the engine's

| File | What it does |
| --- | --- |
| `romtool.py` | Joins the zip's chips into `data/<region>.bin`: found by CRC, interleaved as the game's `REGIONS` say, with the parts of a region the board shows again (`MIRRORS`). The tables on every CPU board of the family (the TGP's, and 1/x and 1/sqrt(x)) are added by themselves. A set that lacks chips is refused before anything is written, naming them; a zip inside a zip is looked into. |
| `analyze.py` | Walks the i960's program from what the hardware reads (the reset's first instruction, the interrupt table, the system calls): calls, branches, switch tables (in the program or in the data ROM), code pointers in data, the next step of a task, code that follows a text placed behind its call, and, in a C compiler's program, the functions that nothing calls by name. Writes `out/listing.asm`, `out/functions.txt`, `out/report.txt`. |
| `recomp.py` | One C++ function per i960 function, a file for every 8 KB of program, with `gen_decls.h`, the address table and `files.cmake`; the game's hooks are put where its file says. It covers the i960KB's instructions that the games use, the floating point ones in single and in double precision. Does nothing when the program, the game's file and the tools are those of the last run. |
| `recomp_tgp.py` | The TGP's program as one C++ function, `tgp_gen.cpp`. |
| `recomp_m68k.py` | The sound program as one C function on top of Musashi's handlers, `m68k_gen.c`. It needs `m68k_dasm` and `m68k_ops` (their C is here), which a game's build makes with `third_party/musashi` first. |
| `i960.py` | The i960 decoder. Its opcode tables, and what each i960 and TGP instruction does, are MAME's (BSD-3-Clause, [`LICENSE-MAME.txt`](../tools/model2/LICENSE-MAME.txt)). |
| `game.py` | Reads the game's file and fills in the defaults; refuses a file that lacks what it must say or says what the tools do not know. |
| `in_game/` | The files a game copies into its `tools/`: `nico_tools.py`, which finds these tools, and `romtool.py`, `analyze.py`, `recomp.py`, `recomp_tgp.py`, `recomp_m68k.py`, three lines each. |

The generated code includes three headers of what runs it: `i960_rt.h` and
`tgp_native.h` (`model2/board/`) and `m68k_native.h` (`model2/sound/`).

## What is the game's: `tools/model2_game.py`

Plain Python, no ROM content but chip names, CRCs and addresses. The tools'
`game.py` lists every name it may set.

```python
NAME = "Made Up"                 # for messages
SET = "madeup"                   # its ROM set, as MAME names it
BOARD = "2a"                     # or "original"
REGIONS = {                      # each becomes data/<region>.bin
    "program": dict(stride=4, chunk=2, swap=False, files=[("epr-1.12", 0x12345678, 0), ...]),
    ...
}
MIRRORS = {"data": (0xC00000, 0x100000, [0xD00000, 0xE00000, 0xF00000])}

# Found by reading the game's code
CODE_END = 0x5D000               # the program's data begins here
TGP_PROGRAM = (0x5D000, 1700)    # and the TGP's program is in it: offset, words
INLINE_TEXT = {0x4300}           # routines that read a text placed behind their call
TASK_STEP = 0xC                  # where a task keeps the address of its next step
COMPILED = True                  # a C compiler's program: its functions start at multiples of 16

# Hooks: what they call is the game's, declared in its game_hooks.h (i960_rt.h includes it)
BEFORE = {0x19300: "rt_gun_x(c, 0);"}
```

`seeds.txt` and `seeds_m68k.txt` beside it, if they are there, add the entry
points seen by running the game (one hexadecimal address a line).

## How a game runs them

As the Model 3 ones ([MODEL3_TOOLS.md](MODEL3_TOOLS.md#how-a-game-runs-them)):
its own `tools/*.py` keep their names and arguments, and run the engine's from
the archive of the NicoEngine the game pins, or from `NICOENGINE_DIR`. A
NicoEngine older than these tools is refused by name.

## Checked

`tests/model2_tools_test.py` (ctest `model2_tools`, where there is a Python
3.10) runs them on a made-up game with its three programs: the regions and
their mirrors, a set with a chip missing, each way a function is found, the
hooks, when the code is generated again, and a game's `tools/` run from an
archive as a game's build has it and from `NICOENGINE_DIR`. What the generated
code does is the board's checks' to say
([MODEL2_BOARD.md](MODEL2_BOARD.md#checks)): instructions picked at random,
recompiled and interpreted, leave the same.

On 2026-12-31, with Virtua Cop 2's constants and hooks written as such a file
and its real ROM's program, they gave the same as its own scripts, byte for
byte: `build/gen` (2,015 functions in 48 files), the TGP's 1,778 instructions,
the sound program's 3,740, and the listing, functions and report of `out/`.
The ROM tool gave the same nine regions as its own from a stand-in zip with
the same layout. Compared again with the tools as they are since the board came
in, all is the same but how the 153 `muli` are written (as unsigned
multiplications, which C++ lets overflow; the result is the same).

Virtua Cop's program (the original board's; a C compiler's, `COMPILED`) from
its real ROM: 1,874 functions in 60 files, its TGP's 2,024 instructions, in
two seconds. The 17 places the tools say they could not translate are data
taken for code (the interrupt vectors, texts and tables between functions):
the game has played for 27,609 frames with no function missing. Its sound
program is not translated (see above).

## Who uses them

| Game | Since | Its file |
| --- | --- | --- |
| Virtua Cop 2 | not yet: still its own scripts | written for the check above |
| Virtua Cop | not yet: checked with no window | written for the check above |
