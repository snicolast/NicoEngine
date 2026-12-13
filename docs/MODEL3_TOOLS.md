# The Model 3 tools

Every Model 3 recompilation turns the player's own ROM into C++ the same
way: its chips are joined into the board's regions (`data/*.bin`), the
PowerPC program in the CROM is walked from the reset vector, and each of its
functions becomes a C++ function (`build/gen`). Each game used to keep its
own copy of the three scripts that do it; the copies differed only in a few
constants at their top. They are the engine's now, in
[`tools/model3/`](../tools/model3/), and what differs is the game's, in one
file of its own.

This is the first piece of the Model 3 kit: what every Model 3 game needs of
its board coming from the engine it pins, so that a new port starts with its
recompiled program and its own hooks alone.

## What is the engine's

| File | What it does |
| --- | --- |
| `romtool.py` | Joins the zip's chips into `data/<region>.bin`: found by CRC, byte-swapped and interleaved as the game's `REGIONS` say (Supermodel's Games.xml stride, chunk and byte_swap). A set that lacks chips is refused before anything is written, naming them; a zip inside a zip is looked into. |
| `analyze.py` | Rebuilds the RAM image as the boot code does (a copy table, or fixed copies) and walks the program: calls, branches, switch tables, function pointers built in code and, if asked, found in data. Writes `out/listing.asm`, `out/functions.txt`, `out/report.txt`. |
| `recomp.py` | One C++ function per PowerPC function, 40 to a file, with `fns.h`, the address table and `files.cmake`; the game's hooks are put where its file says. |
| `ppc.py` | The 603e decoder both use. |
| `game.py` | Reads the game's file and fills in the defaults; refuses a file that lacks what it must say or says what the tools do not know. |
| `in_game/` | The four files a game copies into its `tools/`: `nico_tools.py`, which finds these tools, and `romtool.py`, `analyze.py`, `recomp.py`, three lines each. |

## What is the game's: `tools/model3_game.py`

Plain Python, no ROM content but chip names, CRCs and addresses. The tools'
`game.py` lists every name it may set; the defaults are a Step 2.x board's.

```python
NAME = "Made Up"                 # for messages
SET = "madeup"                   # its ROM set, as MAME and Supermodel name it
REGIONS = {                      # each becomes data/<region>.bin
    "crom": dict(stride=8, chunk=2, swap=True, files=[("epr-1.20", 0x12345678, 0), ...]),
    ...
}
# Step 1.5 games: a 2 MB CROM and the boot code's copy table
# CROM_BASE = 0xFFE00000; BOOT_COPY_TABLE = 0xFFF00058; RAM_ENTRY = 0

# Hooks found by reading the game's code: what they call is the game's runtime's (ppc_rt.h)
IDLE_LOOPS = {0x001182A0}                                   # vblank waits
AFTER = {0x0002EAB4: lambda i: f"c.r[{i.d}] = rt_text_region(c.r[{i.d}]);"}
BEFORE = {0x0000D49C: "rt_gun_aimed(...);"}
ON_ENTRY = {0x00048B44: "if (rt_subtitles_off()) return;"}
WRAP = {0x0003BE44: ("uint32_t lr = c.lr;", "rt_projected(lr);")}
```

`extra_entries.txt` beside it, if there is one, adds functions by hand (one
address a line), as `out/missing.txt` adds those the runtime met.

## How a game runs them

The game's build runs its own `tools/romtool.py`, `analyze.py` and
`recomp.py` as before (`build.bat`, NicoLauncher's `hub.toml`), with the same
arguments. Each calls `nico_tools.run()`, which:

1. takes the tools from `NICOENGINE_DIR` when it is set (a NicoEngine folder:
   working on the tools themselves);
2. otherwise reads them straight from the archive of the NicoEngine the game
   pins (the `NicoEngine` line of its `third_party/deps.txt`, downloaded to
   `third_party/downloads/` before these steps run), without unpacking it;
3. runs the tool with the game's `tools/model3_game.py` first.

A NicoEngine older than these tools is refused by name: pin a newer one.

## Checked

`tests/model3_tools_test.py` (ctest `model3_tools`, where there is a Python
3.10) runs them on a made-up game: the interleaving, a set with a chip
missing, the boot code's copy, the functions found, each kind of hook, and a
game's `tools/recomp.py` run from an archive as a game's build has it and from
`NICOENGINE_DIR`.

On 2026-12-10, with The Lost World's and Star Wars Trilogy's own scripts'
constants and hooks written as such files, the engine's `recomp.py` gave the
same `build/gen` as each game's own script, file for file, and the engine's
`romtool.py` the same regions as Star Wars Trilogy's.

## Who uses them

| Game | Since | Its file |
| --- | --- | --- |
| L.A. Machineguns | its start (nicolam-dev PR 3) | `tools/model3_game.py` |
| The Lost World | 2026-12-13 (LostWorldNative PR 292, news 44) | `tools/model3_game.py`: its own scripts deleted. Checked on 2026-12-12 with the real ROM at `deb27de`: the same `build/gen`, `out/` listing and report and `data/ram_boot.bin` as its scripts gave |
| Star Wars Trilogy | 2026-12-13 (StarWarsTrilogyNative PR 188) | `tools/model3_game.py`: its own scripts deleted. Checked on 2026-12-13 with the real ROM at `3712ebe`: the same `build/gen`, `out/` listing, functions and report, `data/ram_boot.bin` and ROM regions as its scripts gave |
| Sega Rally 2 | not yet: still its own recompiler | Step 2.0: its recompiler is compared with these first, as the others were |

A game that moves to them runs `get_deps` before its ROM steps (the tools
are read from the pinned archive; Star Wars Trilogy's `build_linux.sh` and
`build_mac.sh` run a `tools/get_deps.sh` for that), and any script of its
own that imported its old `analyze.py` takes the engine's through `nico_tools.engine_tools()`
(The Lost World's `tools/encounters.py`).
