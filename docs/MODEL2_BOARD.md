# The Model 2 board kit

`model2/` runs a Model 2 game's recompiled program (the C++ that
[`tools/model2/`](MODEL2_TOOLS.md) writes to the game's `build/gen`) on a PC:
what [`model3/board/`](MODEL3_BOARD.md) is for that board. It was Virtua Cop
2's own runtime until now; a new port of the family starts on it.

It names no game. A game says which board it has and what its guns give, and
adds what is its own.

## Which boards

`Model2Kind`, set before the ROM is loaded:

| | `Original` | `CRX2A` (2A-CRX) |
| --- | --- | --- |
| i960, TGP, display list, timers, interrupts | yes | yes |
| RAM at 0x200000 | 128 KB, then the program ROM again | 256 KB |
| The players' inputs | the I/O board with its own Z80, through the RAM it shares with the i960: its program is not run, each command's answer is made here | the I/O chip (315-5649) and the gun board |
| Sound | not yet: it is the Model 1's sound board | the 68000 and the SCSP |

The 2B and the 2C have other geometry processors and are not covered.

## What is in it

| File | What it is |
| --- | --- |
| `board/bus.*` | The memory map: program and data ROM, every RAM, and through `Model2Board` the devices. The recompiled program and the reference interpreter share it. Whole pages of plain ROM and RAM have a shortcut the recompiled code looks at first. |
| `board/model2_board.*` | The devices around the i960: interrupt controller, timers, the frame (57.52 Hz), the display list's upload, the video registers a renderer needs, the UART to the sound board, and the inputs of each board. Time is counted in instructions, two cycles each: an approximation, as before. |
| `board/model2_tgp.*`, `mb86233.*` | The geometry processor with its FIFOs, tables and banks. The game uploads its program; when it is word for word the one `recomp_tgp.py` translated, the translation runs (`tgp_native.h`), otherwise MAME's interpreter. |
| `board/i960_rt.*` | The runtime the recompiled code includes: registers and calls, memory, comparisons, floating point in single and double precision, interrupts. A game's hooks (`BEFORE` in its `tools/model2_game.py`) call functions the game declares in its own `game_hooks.h`, which it includes when the game has one. |
| `board/program.*` | Runs the program from its reset until so many instructions have gone (`run_limit`). |
| `board/nvram.*`, `eeprom93c46.h` | What the board keeps without power, in a file written off the game's thread: the battery RAM (settings, high scores) and the EEPROM. |
| `board/board_check.cpp` | A game on the board with nothing on screen (and its sound in a WAV file with `--wav`), at full speed, with coins, buttons and guns given by frame (`check_script.h`): prints the board's report and a hash of each RAM. It can also check the scene and draw the board's own picture ([MODEL2_SCENE.md](MODEL2_SCENE.md)). |
| `sound/sound_board.*` | The 2A-CRX's sound board: the 68000 (Musashi, with the recompiled program where there is one, `m68k_native.h`) and the SCSP. |
| `sound/scsp.*`, `scspdsp.*` | The SCSP as MAME has it for this board, its DSP's program taken apart once. Not Model 3's (`model3/sound/scsp.*`), which has two chips and other needs. |
| `sound/sound_host.*` | The sound board kept at the main board's time, each byte arriving when it was sent. Music and effects can have a board and a volume each (`split`, `boards_of`), and commands can wait until the sound program is up (`ready`): both off unless a game asks. |
| `reference/` | MAME's i960 interpreter on this same board, a program of its own: what a recompiled program is compared with. And MAME's 3D, for the scene kit's checks. |

The map, the devices, the TGP, the SCSP and the interpreter come from MAME
(BSD-3-Clause, [`LICENSE-MAME.txt`](../model2/board/LICENSE-MAME.txt)); each
file says from which of its files.

## What a game gives it

`model2/kit.cmake` lists the files for a game's own program
(`NICO_MODEL2_BOARD_SOURCES`, `NICO_MODEL2_SOUND_SOURCES`,
`NICO_MODEL2_REFERENCE_SOURCES`, `NICO_MODEL2_INCLUDE`), which adds its
`build/gen`.

`bus_board().wiring`, before `bus_load("data/program.bin")`: the `kind` and,
for each player, `gun_range` (the values its gun gives at the edges of the
4:3 screen, which each game calibrates its own way: MAME's `PORT_MINMAX`).
Optional: `on_vblank` (a host that draws reads the display list there, when
`list_starts()` says the board would) and
`on_sound_byte` (`SoundHost::start` takes it). `bus_load` fills in the rest.

While it runs, whoever hosts the game sets the buttons (`in0`, `in1`, `in2`,
active low, and the switches) and aims with `aim(player, x, y)`: 0 to 1 over
the 4:3 screen, off it to reload, and beyond its sides with `aim_side` when
the picture is wide. `bus_ram(Ram::...)` and `bus_peek32` read the machine
without touching a device.

When the program jumps to code the tools did not find, the run stops and says
where; the address goes to `missing_code.txt`, to be added to the game's
`seeds.txt`.

## Not in it yet

- The original Model 2's sound board (a 68000, a YM3438 and two MultiPCM).
- A second control panel on the original's I/O board: it answers that there
  is none.
- Drawing: what is on screen is read by the scene kit
  ([MODEL2_SCENE.md](MODEL2_SCENE.md)), and each game still draws it itself.
- The engine's side of a Model 2 game (an adapter as `model3/`'s).

## Checks

Without a ROM, each time the engine is built with its tests:

- `tests/model2_board_test.cpp` (`model2_board`): both boards' memory map and
  the shortcut's pages, interrupts, timers, the UART, the players' inputs as
  each board gives them, the EEPROM bit by bit, the battery's file, the TGP's
  upload and FIFOs, and the display list.
- `tests/model2_board/` (`model2_program`, where there is a Python 3.10): a
  made-up game is recompiled as a game's build does it and compared with the
  reference: the same registers and the same bytes in every RAM, on both
  boards, with the TGP translated and interpreted. Its program does what the
  games do and runs functions of instructions picked at random.
- `tests/model2_sound_test.cpp` (`model2_sound`): a made-up sound program
  makes the same sound recompiled and interpreted, bytes arrive at their time,
  and with music and effects apart each command goes where the game says.

With real ROMs, on 2026-12-31, on their owner's PC and with no window:

| | Against | Instructions | Frames | Result |
| --- | --- | --- | --- | --- |
| Virtua Cop 2, two players, coins, shots | its own runtime | 6,000 million | 27,609 | every RAM the same, and the WAV byte for byte |
| Virtua Cop 2 | the reference | 400 million | 1,840 | the same, with the TGP translated and interpreted |
| Virtua Cop, attract mode, one and two players | the reference | 5,000 million | 23,008 | the same with the TGP translated, and over 4,000 million with it interpreted; coins count, START begins, shots take bullets |

To compare a game's program this way, build `board_check` and
`i960_reference` with its `build/gen` and give both the same options:

```
board_check    --image data/program.bin --board 2a --guns 137 630 36 425 \
               --press 700 5 coin1 --press 900 5 start1 --steps 400000000 --dump a.bin
i960_reference (the same) --dump b.bin
```

`a.bin` and `b.bin` must be the same file. When they are not, a build with
`-DRT_TRACE` and `--trace FROM TO` prints the instructions of a range as the
reference does, and the first line that differs is the fault.

Comparing found faults on both sides. The runtime's conditional compares
(`concmpi`, `concmpo`) compared always, as they do in the game it comes from.
MAME's `addc` lost its carry and its `dmovt` cleared half of AC; both are put
right in `reference/i960_core.cpp`, marked there.
