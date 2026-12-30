/* Nvram (nvram.h) */
#include "nvram.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include "bus.h"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>                   /* MoveFileExA */
#endif

/* `to` replaced by `from` in one step: a crash in between leaves the old file or the new one,
 * never neither (a plain rename does not replace a file on Windows) */
static bool replace_file(const std::string &from, const std::string &to)
{
#ifdef _WIN32
  return MoveFileExA(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
  return rename(from.c_str(), to.c_str()) == 0;
#endif
}

std::vector<uint8_t> Nvram::image() const
{
  std::vector<uint8_t> d(id.begin(), id.end());
  for (uint16_t w : bus_board().eeprom.mem) { d.push_back(uint8_t(w)); d.push_back(uint8_t(w >> 8)); }
  const std::vector<uint8_t> &ram = bus_ram(Ram::Backup1);
  d.insert(d.end(), ram.begin(), ram.end());
  return d;
}

void Nvram::load()
{
  if (path.empty()) return;
  std::vector<uint8_t> now = image(), d(now.size());
  FILE *f = fopen(path.c_str(), "rb");
  const bool ok = f && fread(d.data(), 1, d.size(), f) == d.size() && !memcmp(d.data(), now.data(), 8);
  if (f) fclose(f);
  if (!ok) return;                               /* no file yet (or not ours): the board starts blank */
  for (int i = 0; i < 64; i++) bus_board().eeprom.mem[i] = uint16_t(d[8 + i * 2] | d[9 + i * 2] << 8);
  std::copy(d.begin() + 8 + 128, d.end(), bus_ram(Ram::Backup1).begin());
  queued = d;
}

void Nvram::save_later()
{
  if (path.empty()) return;
  std::vector<uint8_t> d = image();
  std::lock_guard<std::mutex> g(lock);
  if (d == queued && !failed) return;
  queued = std::move(d);
  pending = true;
  failed = false;
  if (!writer.joinable()) writer = std::thread(&Nvram::write_loop, this);
  wake.notify_one();
}

void Nvram::save()
{
  save_later();
  std::unique_lock<std::mutex> g(lock);
  done.wait(g, [&] { return !pending && !busy; });
}

void Nvram::stop()
{
  {
    std::lock_guard<std::mutex> g(lock);
    if (!writer.joinable()) return;
    quitting = true;
    wake.notify_one();
  }
  writer.join();                                 /* the writer finishes what was pending first */
  quitting = false;
}

void Nvram::write_loop()
{
  std::unique_lock<std::mutex> g(lock);
  for (;;)
  {
    wake.wait(g, [&] { return pending || quitting; });
    if (!pending) return;
    const std::vector<uint8_t> d = queued;
    pending = false;
    busy = true;
    g.unlock();
    const std::string tmp = path + ".tmp";
    FILE *f = fopen(tmp.c_str(), "wb");
    bool ok = f != nullptr;
    if (f)
    {
      ok = fwrite(d.data(), 1, d.size(), f) == d.size();
      ok = fclose(f) == 0 && ok && replace_file(tmp, path);
      if (!ok) remove(tmp.c_str());
    }
    g.lock();
    busy = false;
    if (!ok && !pending) failed = true;          /* tried again at the next save */
    done.notify_all();
  }
}
