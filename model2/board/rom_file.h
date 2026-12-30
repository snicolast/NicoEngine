/* Reading a file whole: what romtool.py took from the player's ROM. */
#pragma once
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace rom_file {

/* The whole file into `out`. False, with `out` empty, when it cannot be opened or read */
inline bool read(const std::string &path, std::vector<uint8_t> &out)
{
  out.clear();
  FILE *f = fopen(path.c_str(), "rb");
  if (!f) return false;
  bool ok = fseek(f, 0, SEEK_END) == 0;
  const long n = ok ? ftell(f) : -1;
  ok = n >= 0 && fseek(f, 0, SEEK_SET) == 0;
  if (ok)
  {
    out.resize(size_t(n));
    ok = fread(out.data(), 1, out.size(), f) == out.size();
  }
  fclose(f);
  if (!ok) out.clear();
  return ok;
}

/* The folder of a path with its final separator ("data/program.bin" -> "data/"), or "" when
 * the path has none */
inline std::string folder_of(const std::string &path)
{
  const size_t slash = path.find_last_of("/\\");
  return slash == std::string::npos ? std::string() : path.substr(0, slash + 1);
}

}  // namespace rom_file
