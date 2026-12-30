/* The 2A-CRX's sound board: a 68000 at 11.2896 MHz and the SCSP, which share 512 KB of RAM. The
 * main board talks to it through a MIDI link (its i8251 UART into the SCSP's MIDI input).
 * Memory map after MAME's model2.cpp (model2_snd; BSD-3-Clause, ../board/LICENSE-MAME.txt). The 68000 is Musashi, whose CPU state is
 * global: each Model2Sound keeps its own copy and puts it in place before it runs
 * (activate()), so there can be several boards (sound_host.h: music and effects apart).
 * The original Model 2 has another sound board, the Model 1's: this is not it. */
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "scsp.h"

struct Model2Sound
{
  static constexpr int SAMPLE_RATE = Scsp::SAMPLE_RATE;
  static constexpr int CYCLES_PER_SAMPLE = 256;          /* 11,289,600 / 44,100 */

  std::vector<uint8_t> ram, rom, samples;                /* big-endian, as the 68000 sees them */
  Scsp scsp;
  uint32_t irq_lines = 0;                                /* bit n: level n asserted by the SCSP */
  uint64_t generated = 0;                                /* samples made since the reset */
  uint64_t midi_bytes = 0;
  std::vector<int16_t> out;                              /* interleaved stereo not yet taken by the host */
  bool use_native = true;                                /* run the recompiled program (m68k_native.h) when it matches */
  bool native_ok = false;                                /* the program in `rom` is the one that was recompiled */

  Model2Sound() = default;
  ~Model2Sound();                                        /* lets go of Musashi's 68000 if it is this board's */
  Model2Sound(const Model2Sound &) = delete;
  Model2Sound &operator=(const Model2Sound &) = delete;
  /* sound_program.bin and sound_samples.bin (tools/model2/romtool.py) in `datadir` */
  bool load(const std::string &datadir);
  void reset();
  void midi(uint8_t byte) { activate(); midi_bytes++; scsp.midi_in(byte); }
  /* makes this board's 68000 the one Musashi runs */
  void activate();
  std::vector<uint8_t> cpu_state;                        /* Musashi's context while another board runs */
  /* runs CPU and chip until `total` samples exist since the reset; they are appended to `out` */
  void run_to(uint64_t total);
  void report() const;

  uint32_t read(uint32_t a, int bytes);
  void write(uint32_t a, uint32_t v, int bytes);
};
