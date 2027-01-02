# The Model 3 board kit

`model3/board/` runs a Model 3 game's recompiled program (the C++ that
`tools/model3/recomp.py` writes to the game's `build/gen`, see
[MODEL3_TOOLS.md](MODEL3_TOOLS.md)) on a PC. Until now each game carried its
own copy of this (`src/runtime/runtime.cpp` and its neighbours in The Lost
World and Star Wars Trilogy); a game that starts on the kit carries none, and
both of those now run on it too.

It names no game. A game describes its board and adds what is its own.

## What is in it

| File | What it is |
| --- | --- |
| `board.h`, `board.cpp` | The board: RAM, the fixed and banked CROM (laid out as Step 1.x or 2.x has it), the device pages, the Step 2.x mirror of the system devices at `0xFExxxxxx`, the PCI configuration (the MPC105 and the 53C810 on Step 1.x, the MPC106 on 2.x), the interrupt controller, the frame's timeline (424 lines, VBlank, the Real3D ping-pong flip), the decrementer and time base, the Real3D DMA (2.x), the texture FIFO and texture port, the RTC, the security chip (2.x), the I/O board's inputs and ADC, the MIDI port's interrupts, the game thread and its pacing. Everything `ppc_rt.h` declares for the recompiled code. The plain memories (the Real3D's, the texture FIFO, the 2D layers below their registers) take whole halfwords and words at once, and the 2D layers' pages are copied at each vblank only when the game wrote them (`BoardShared::video_page_serial` says which). The copy waits for the VBlank's interrupt to be done: it comes in the last line and may go on past it, between moving a layer and writing its tiles. |
| `security5881.h` | The Sega 315-5881 security chip whole: the cipher and the decompression a game asks it for when it keeps data encrypted (2D pictures). Ported from MAME's `315-5881_crypt.cpp` (BSD-3-Clause, its notice in the file); a header that `board.cpp` includes. |
| `scsi53c810.*` | The NCR 53C810 of Step 1.x boards, which the games use only to copy blocks (SCRIPTS of Memory Moves and an INT) between RAM and the Real3D. From The Lost World's. |
| `ppc_rt.h` | The runtime the recompiled code includes. A game's hooks (`BEFORE`, `AFTER`, `ON_ENTRY`, `WRAP` in its `tools/model3_game.py`) call functions the game declares in its own `game_hooks.h`, which `ppc_rt.h` includes when the game has one. |
| `r3d_memory.h`, `.cpp` | The Real3D's memory as the renderer reads it: the frames the board publishes (`R3DFrameState`), their reader, and texture RAM. `R3DFrameState::extra` holds what a game adds to its frames. |
| `eeprom.*`, `jtag.*`, `disk_writer.*` | The 93C46 EEPROM, the Real3D's JTAG chain (Step 2.1 checks the ASICs' IDs at boot), the EEPROM's file written off the game thread. |
| `../sound/sound_board.*` | The sound board: its 68000 and two SCSPs, fed by the MIDI port; a game mixes its own sound over it (`mix_over`). From The Lost World's, with that game's weather left to it. |
| `../sound/scsp.*` | The SCSP: slots, envelopes, LFOs, DSP, timers, MIDI. |
| `../sound/song_to_wav.cpp` | A tune of the sound board alone, from the player's ROM to a WAV file: the menus' music of a game's program (`cmake/nico_menu_song.cmake`). |
| `../sound/audio_stream.*`, `audio_out.*` | The four channels to the PC's output (WASAPI; nothing heard off Windows yet). |
| `third_party/musashi` | Karl Stenerud's 68000 (MIT licence, its readme), as the games kept it; its opcode tables are made by its generator at build time. |
| `board_check.cpp` | A game on the kit with no window (and its sound written to a WAV file with `--wav`): runs N vblanks at full speed and prints the board's report, the 3D frames closed, hashes of RAM and the 2D layers, and can write RAM, the 2D layers' memory and texture RAM to files. Compiled with a game's `build/gen`. |

## What a game gives it

`BoardConfig`: the Step (1.5, 2.0 or 2.1), the CPU's speed, the PVR, the
reset vector and, for a game with a security chip, either where in its RAM
the game keeps the text the chip must hand back (`security_text`, a game
that only compares it) or the chip's key (`security_key`, as MAME gives it
for the game) for a game that has the chip decrypt its data.

`BoardGame`, all optional: a device of its own (`read8`, `write8`), its work
at each VBlank (outputs, marks the renderer reads), what it decides from the
frame's 2D layers once they are copied (`screen`: the end of a boot run
through at full speed), a scene of its own between the host's hold and the
frame's pacing (`before_pace`, with `board_step_frame`, `board_publish` and
`board_resync`), the bytes it sends the sound board (`midi`), the sound
boards' frame (`sound_frame`), what it adds to a 3D frame (`closing_frame`),
the functions it asked to hear about (`rt_hook_function`, then `entered`),
the indirect calls it answers itself (`call`: a mode of its own in place of
one of the program's functions), the program's waits for the vblank while
it asks (`board_call_idle`, then `idle`: where it takes or puts back the
program's whole state) and the functions the program called that are not
recompiled (`missing`: to note them for its next build).

Its frames by the screen's refreshes (Sync to monitor): `board_by_refresh`
with the rate measured, then `board_refreshed` for each refresh, which begins
a frame. The sound boards then make as much sound a frame as it lasts, so the
output neither runs dry nor piles up at 57 or 58 Hz. With no refresh for a
frame's time more than one takes, the game goes on by its clock. Who shows
the game decides when, with `frame/monitor_sync.h`.

Two commits have only this on top of an earlier engine, for a game's own
program that stays there until it is tried with the rest: `b4a2398`
(81b7d37, The Lost World) and `f151d6f` (2064332, Star Wars Trilogy).

A game's saved states: `game_state.h` takes and puts back the whole program
within a run, at one of its waits for the vblank (`GameState`), and keeps the
one a main menu goes back to (`HomeState`: the game's `idle` hands it the
wait, and keeps the sound board's memory beside it). Underneath, or for a
state of a game's own: the CPU's state (`g_ctx`) and RAM are the game's to
copy; `board_save_memory` and `board_load_memory` take and put back the
devices' memory and texture RAM (the Real3D's pages the last frame holds are
shared with it, not copied), `board_midi_control` the sound board's
interrupts as the game set them, `board_in_interrupt` whether the program is
inside an interrupt's handler.

Its sound, beside the sound board: a 68000 of its own (a music board) on the
same Musashi, through `g_m68k_bus` while it runs; voices it mixes its own way
(`ScspVoices`: told of each key-on, it takes a slot and adds its direct
output itself, with the chip's own levels from `Scsp::level`); the loud
effects' direct output raised (`Scsp::set_effect_boost`); the looping voices
faded out a while (`Scsp::quiet_loops`); and its own sound over the board's
(`SoundBoard::mix_over`). All of them off unless a game asks.

`board_seconds()` is the steady clock from its own origin (Windows: the
QueryPerformanceCounter's), so a host that keeps its own clock that way
compares it with the frames' times as they are. `board_roms()` holds the
ROMs (a host may fill it before `board_init`), `board_read` reads device
memory for dumps, and `BoardShared::busy_us` / `busy_frames` sum the game
thread's own time, without its waits.

A game's module (`cmake/nico_game_module.cmake`) compiles the kit's parts
its side names: `set(NICO_GAME_KIT board sound)` in its
`src/engine/nico_game.cmake`. A game's own program takes the same files from
`model3/kit.cmake` (`NICO_KIT_BOARD_SOURCES`, `NICO_KIT_SOUND_SOURCES`,
`NICO_KIT_INCLUDE`). A game with no `src/video/r3d_state.cpp` of
its own reads the Real3D's memory through the kit's `r3d_memory.cpp`.
A side that also names `scene` draws with the kit's scene builder and 2D
layers ([MODEL3_SCENE.md](MODEL3_SCENE.md)) instead of its own `src/video`,
and gets the engine's 68000 (`third_party/musashi`) when it names none of
its own (`NICO_GAME_MUSASHI`).

`BoardInputs`: whoever hosts the game sets the I/O board's ports (system,
each player's) and the ADC's eight channels; the game says what its bits and
channels are.

## Not in it yet

- A music board (the DSB): the game's, run through `g_m68k_bus` and mixed
  with `mix_over`.
- A drive board (a lever's force feedback): the game's, through
  `read8`/`write8`.

## Checks

- `tests/model3_sound_test.cpp`: the sound board with a stand-in 68000
  program, a second of frames, a game's mix taking its turn.

- `tests/model3_board_test.cpp`: a stand-in program through the devices, the
  inputs, the security chip, a closed 3D frame, the 2D layers' copy and the
  VBlank's interrupts.
- `tests/model3_board_step1_test.cpp`: the same kit as a Step 1.5 board: the
  CROM's layout, the PCI bus with no 0xFE mirror, a 53C810 Memory Move into
  polygon RAM, the plain memories' halfwords and words, the 2D layers' pages
  copied only when written, a call the game answers, a missing function, and
  the devices' memory saved at a wait for the vblank and put back.
- L.A. Machineguns' program (from the player's ROM, on their PC) on the kit
  with `board_check`: 3,000 vblanks in 6 s with no function missing and no
  untranslated instruction met, 3D frames closed every frame after the boot,
  the 2D layers showing INSERT COIN(S) and © SEGA 1998; with a coin and START
  the game goes into its first mission (LAS VEGAS, DESTROY TARGET IN THIS
  AREA). With its sound board on, 78 s of sound: silent through the boot,
  then the attract and the mission (loudness 0.06 to 0.21 of full scale).
