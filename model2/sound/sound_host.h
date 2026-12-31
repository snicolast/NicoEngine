/* Glue between Model2Board and Model2Sound: MIDI bytes from the main board's UART go to the
 * sound board at their own time, and the sound board is kept running up to the main CPU's
 * time (44,100 samples per 12,500,000 instructions). Optionally writes everything to a WAV.
 *
 * Music and effects apart (split): the games send three-byte commands, a0 XX YY, and their
 * sound program hands the SCSP's slots out in turn to both, so they cannot be told apart in
 * one chip. Instead a second sound board (fx) gets the commands that the game says are effects
 * (boards_of) and the first only the music, and their outputs are mixed with a gain each. Every
 * other byte goes to both. Without split (the default) there is one board, as the arcade.
 *
 * Both boards' memories are in it, over a megabyte: static or on the heap, never on a stack. */
#pragma once
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>
#include "model2_board.h"
#include "sound_board.h"

struct SoundHost
{
  Model2Sound sound;                                     /* everything, or the music alone when split */
  Model2Sound fx;                                        /* the effects, when split */
  bool on = false;
  bool split = false;                                    /* set before start() */
  /* when split, where a command goes, by its second byte: 1 the music's board, 2 the effects', 3
   * both. The game's: which of its commands start a tune and which are effects and voices */
  int (*boards_of)(uint8_t kind) = [](uint8_t) { return 3; };
  float music_gain = 1.f, fx_gain = 1.f;                 /* when split */
  uint8_t packet[3] = {0};                               /* the command being received, when split */
  uint64_t packet_at[3] = {0};                           /* the sample each of its bytes came at */
  int packet_len = 0;
  /* when split, a command goes to its board once its kind is known, two bytes late, but byte by
   * byte as it came: the sound program takes one byte per MIDI interrupt, and three at once put
   * it out of step (the effects board then stopped taking commands: a looping sound left on) */
  struct Pending { uint64_t at; int to; uint8_t byte; };
  std::vector<Pending> pending;
  bool log_bytes = false;                                /* each byte from the main board, printed */
  FILE *wav = nullptr;
  uint64_t wav_samples = 0;
  int peak = 0;

  /* A sound program takes its time to start after the reset, and a command that comes before it
   * is ready can leave the board silent until the next one. With ready (in samples, set before
   * start(); 0, none, as the arcade) nothing reaches the boards before it: what comes earlier
   * waits, and goes in order, a UART byte's time apart */
  uint64_t ready = 0;
  static constexpr uint64_t BYTE_TIME = 14;              /* 10 bits at 31,250 baud, in samples */
  uint64_t held_until = 0;                               /* the time given to the last byte held for `ready` */
  /* the sample at which a byte that came at sample t goes to the boards */
  uint64_t when(uint64_t t)
  {
    if (!ready || (t >= ready && t > held_until)) return t;
    held_until = std::max(ready, held_until + BYTE_TIME);
    return held_until;
  }

  static uint64_t samples_at(uint64_t insns)
  {
    return insns * Model2Sound::SAMPLE_RATE / (Model2Board::CPU_HZ / Model2Board::CYCLES_PER_INSN);
  }

  bool start(const std::string &datadir, Model2Board &b, const char *wav_path);

  /* both boards from their reset again (the machine's reset) */
  void reset();

  /* both boards (the one, when not split) run to sample t, the pending bytes given to them at their time */
  void advance(uint64_t t);

  /* when split: a byte due at sample t (later than the boards' time if held for `ready`) to the
   * music board, the effects board or both */
  void route(uint8_t byte, uint64_t t);

  /* brings the sound up to the board's time; the new samples stay in sound.out */
  void catch_up(Model2Board &b);

  /* writes pending samples to the WAV, if there is one */
  void record();

  void drain() { record(); sound.out.clear(); }

  void finish();
};
