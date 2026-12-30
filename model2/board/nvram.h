/* What a Model 2 keeps without power, in a file: the 16 KB of battery RAM (settings,
 * bookkeeping, high scores) and the EEPROM's 64 words (the 2A-CRX's own, or the one on the
 * original's I/O board). The file: eight bytes the game chooses, the EEPROM's words, the RAM. */
#pragma once
#include <array>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct Nvram
{
  std::string path;                    /* empty: nothing is read or written */
  std::array<char, 8> id{};            /* how the file starts: another game's, or another layout's, is not read */

  std::vector<uint8_t> image() const;
  /* the file into the board, if there is one and it is this game's; after bus_load() */
  void load();
  /* writes the file if something changed since the last time, and waits until it is written */
  void save();
  /* the same without waiting: the memory is copied now and written by a thread of its own, so
   * a slow disk (or an antivirus looking at the new file) never holds the game */
  void save_later();
  /* the last save written, and the thread gone */
  void stop();
  ~Nvram() { stop(); }

private:
  std::vector<uint8_t> queued;   /* the last image handed to the writer (or read at the start) */
  bool pending = false, busy = false, failed = false, quitting = false;
  std::mutex lock;
  std::condition_variable wake, done;
  std::thread writer;
  void write_loop();
};
