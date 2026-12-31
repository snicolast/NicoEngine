// license:BSD-3-Clause
// copyright-holders:R. Belmont, Olivier Galibert, ElSemi, Angelo Salese, Matthew Daniels
/* What each command does is MAME's model2_v.cpp (geo_process_command and the functions it
 * calls, and what model2_3d_push does with their words). */
#include "display_list.h"
#include <algorithm>
#include <bit>
#include <cstring>

namespace model2 {

static inline float as_float(uint32_t v) { return std::bit_cast<float>(v); }
/* a number as the rasterizer gets it: its top 24 bits */
static inline float cut(float v) { return as_float(std::bit_cast<uint32_t>(v) & ~0xffu); }

/* The list's words one by one, and zeros past the buffer's end */
struct DisplayList::Reader
{
  const uint32_t *words;
  size_t count, at;
  uint32_t next() { return at < count ? words[at++] : (at++, 0u); }
  float number() { return as_float(next()); }
  void skip(size_t n) { at = n > count ? count : at + n; }
  bool over() const { return at >= count; }
  /* no more than what is left: a count read from a damaged list */
  uint32_t few(uint32_t n) const { return uint32_t(std::min<size_t>(n, at < count ? count - at : 0)); }
};

DisplayList::DisplayList(const uint32_t *polygon_rom, size_t polygon_words)
  : polygon_mask_(uint32_t(polygon_words - 1)), rom_meshes_(polygon_rom, polygon_words),
    raster_(std::make_shared<RasterRam>())
{
  for (auto &r : polygon_ram_) r.assign(0x8000, 0);
}

/* DrawList::setups' number of the light and detail settings as they are now */
uint32_t DisplayList::setup(DrawList &out)
{
  if (setup_changed_ && (out.setups.empty() || std::memcmp(&out.setups.back(), &setup_, sizeof setup_) != 0)) out.setups.push_back(setup_);
  setup_changed_ = false;
  return uint32_t(out.setups.size() - 1);
}

uint32_t DisplayList::ram(DrawList &out)
{
  if (out.rams.empty() || out.rams.back() != raster_) out.rams.push_back(raster_);
  raster_given_ = true;
  return uint32_t(out.rams.size() - 1);
}

/* Command 04 or 14, a word of it */
void DisplayList::raster_write(uint32_t &address, uint16_t v)
{
  if (raster_given_) raster_ = std::make_shared<RasterRam>(*raster_), raster_given_ = false;
  if (address & 0x800000) raster_->texture[address & 0xffff] = v;
  else raster_->log[address & 0x7fff] = uint8_t(v);
  address++;
}

const Mesh *DisplayList::mesh(uint32_t model, DrawList &out)
{
  const bool fast = model & 0x01000000;
  if (!fast && (model & 0x00800000)) return &rom_meshes_.get(model & polygon_mask_);
  const uint32_t at = model & 0x7fff;
  RamMesh &m = ram_meshes_[at | (fast ? 0x01000000u : 0u)];
  if (!m.mesh) m.mesh = std::make_shared<const Mesh>(read_mesh(polygon_ram_[fast].data(), polygon_ram_[fast].size(), at));
  if (m.list != lists_) out.ram_meshes.push_back(m.mesh), m.list = lists_;
  return m.mesh.get();
}

/* Commands 01 and 11: a model */
void DisplayList::object(Reader &in, uint32_t opcode, DrawList &out)
{
  Instance &o = out.instances.emplace_back();
  o.command = opcode >> 23;
  o.texture_points = in.next();
  o.texture_headers = in.next();
  o.model = in.next();
  o.links = in.next();
  if (o.links == 0) o.links = 0xfffff;   /* a count of 0 goes round to the most there can be */
  o.mesh = mesh(o.model, out);
  std::copy(matrix_, matrix_ + 12, o.matrix);
  std::copy(light_, light_ + 3, o.light);
  std::copy(focus_, focus_ + 2, o.focus);
  o.lod = lod_;
  o.setup = setup(out);
  o.ram = ram(out);
  o.mode = uint8_t(mode_ & 3);
  o.window = uint8_t(out.windows.size() - 1);
  o.center = uint8_t((o.command >> 6) & 3);
  o.reverse = (o.command >> 4) & 1;
  o.depth_adjust = depth_adjust_;
  o.depth_before = depth_;
  depth_ = depth_after(o);
}

/* Commands 02 and 12: polygons already placed */
void DisplayList::direct(Reader &in, uint32_t opcode, DrawList &out)
{
  Loose &l = out.loose.emplace_back();
  const uint32_t command = (opcode >> 23) - 1;   /* an object's, for the rasterizer */
  l.before = uint32_t(out.instances.size());
  l.first_word = uint32_t(out.loose_words.size());
  l.ram = ram(out);
  l.window = uint8_t(out.windows.size() - 1);
  l.center = uint8_t((command >> 6) & 3);
  l.reverse = (command >> 4) & 1;
  l.depth_adjust = depth_adjust_;
  l.depth_before = depth_;
  std::vector<uint32_t> &w = out.loose_words;
  w.push_back(command), w.push_back(in.next()), w.push_back(in.next());
  float p0 = 0.f, p1 = 0.f;   /* the depth of the two corners the next polygon takes */
  const auto point = [&]() {
    uint32_t z = 0;
    for (int i = 0; i < 3; i++) z = in.next() >> 8, w.push_back(z);
    return as_float(z << 8);
  };
  p0 = point(), p1 = point();
  while (!in.over())
  {
    const uint32_t attr = in.next();
    if ((attr & 3) == 0) break;
    w.push_back(attr & 0x00ffffff);
    w.push_back(in.next() >> 8);   /* its light */
    w.push_back(in.next() >> 8);   /* its texture detail */
    const float a = point(), b = attr & 1 ? point() : a;
    l.polygons++;
    const float lo = std::min(std::min(p0, p1), std::min(a, b)), hi = std::max(std::max(p0, p1), std::max(a, b));
    switch ((attr >> 10) & 3)
    {
    case 0: break;
    case 1: depth_ = lo; break;
    case 2: depth_ = hi; break;
    case 3: depth_ = 1e10f; break;
    }
    switch ((attr >> 8) & 3)
    {
    case 0: case 2: p0 = a, p1 = b; break;
    case 1: p1 = a; break;
    case 3: p0 = b; break;
    }
  }
  w.push_back(0);
  l.words = uint32_t(w.size()) - l.first_word;
}

bool DisplayList::read(const uint32_t *buffer_ram, size_t words, uint32_t start, DrawList &out)
{
  out.clear();
  lists_++;
  setup_changed_ = true;
  out.windows.push_back(window_);
  depth_ = 1e10f;
  Reader in{buffer_ram, words, 0};
  const auto go = [&](uint32_t address) { in.at = (address & 0x1ffff) / 4; };
  go(start);
  for (uint32_t commands = 0; !in.over() && commands < 0x8000; commands++)
  {
    const uint32_t opcode = in.next();
    if (opcode & 0x80000000) { go(opcode); continue; }   /* a jump */
    switch ((opcode >> 23) & 0x1f)
    {
    case 0x00: break;
    case 0x01: case 0x11: object(in, opcode, out); break;
    case 0x02: case 0x12: direct(in, opcode, out); break;
    case 0x03: case 0x13:   /* a window: first and last corner, then its four centres */
    {
      int16_t v[6][2];
      for (auto &p : v)
      {
        const uint32_t w = in.next();
        const uint32_t x = (w >> 16) & 0xfff, y = w & 0xfff;   /* 12 bits with sign */
        p[0] = int16_t(int32_t(x << 20) >> 20), p[1] = int16_t(int32_t(y << 20) >> 20);
      }
      for (int i = 0; i < 2; i++) window_.viewport[i * 2] = v[i][0], window_.viewport[i * 2 + 1] = v[i][1];
      for (int i = 0; i < 4; i++) window_.center[i][0] = v[2 + i][0], window_.center[i][1] = v[2 + i][1];
      out.windows.push_back(window_);
      break;
    }
    case 0x04:   /* the rasterizer's memory, a word each */
    {
      uint32_t address = in.next();
      for (uint32_t n = in.few(in.next()); n > 0; n--) raster_write(address, uint16_t(in.next()));
      break;
    }
    case 0x14:   /* the same, four bytes to a word */
    {
      uint32_t address = in.next();
      for (uint32_t n = in.few(in.next()); n > 0; n--)
      {
        const uint32_t v = in.next();
        for (int i = 0; i < 4; i++) raster_write(address, uint16_t((v >> (8 * i)) & 0xff));
      }
      break;
    }
    case 0x05: case 0x15:   /* a model for the board's RAM */
    {
      const uint32_t address = in.next();
      std::vector<uint32_t> &ram = polygon_ram_[address & 0x01000000 ? 1 : 0];
      const uint32_t n = in.few(in.next());
      for (uint32_t i = 0; i < n; i++)
      {
        const uint32_t v = in.next();
        if (const size_t at = size_t(address & 0x7fff) + i; at < ram.size()) ram[at] = v;
      }
      if (n) ram_meshes_.clear();
      break;
    }
    case 0x06:   /* light and texture detail settings */
    {
      uint32_t index = (in.next() >> 2) & 0x1f;
      for (uint32_t n = in.next(); n > 0 && !in.over(); n--, index = (index + 1) & 0x1f)
      {
        const uint32_t v = in.next();
        Shade &s = setup_.shade[index];
        s.diffuse = float(v & 0xff), s.ambient = float((v >> 8) & 0xff);
        s.specular_control = v >> 24, s.specular_scale = float((v >> 16) & 0xff);
        setup_.lod[index] = in.number();
      }
      setup_changed_ = true;
      break;
    }
    case 0x16: lod_ = in.number(); break;
    case 0x07: case 0x17: mode_ = in.next(); break;
    case 0x08: case 0x18: depth_adjust_ = int32_t((in.next() >> 8) << 8); break;
    case 0x09: case 0x19: for (float &f : focus_) f = in.number(); break;
    case 0x0a: case 0x1a: for (float &f : light_) f = in.number(); break;
    case 0x0b: case 0x1b: for (float &f : matrix_) f = in.number(); break;
    case 0x0c: case 0x1c: for (int i = 9; i < 12; i++) matrix_[i] = in.number(); break;
    case 0x0d: in.skip(2); unknown++; break;   /* data of the processor's own memory to the rasterizer */
    case 0x0e:   /* the board's own test: 32 words, then 3 for each block of the ROM it adds up */
      in.skip(32);
      in.skip(size_t(in.next()) * 3);
      break;
    case 0x0f: case 0x1f: return true;   /* the end */
    case 0x10: in.skip(1); break;
    case 0x1d: in.skip(1); in.skip(size_t(in.next()) * 3); unknown++; break;   /* a program for the processor */
    case 0x1e: in.skip(1); unknown++; break;
    }
  }
  return false;
}

float depth_after(const Instance &in)
{
  /* the last polygon that has a depth of its own */
  const Mesh &mesh = *in.mesh;
  for (size_t f = std::min<size_t>(in.links, mesh.faces.size()); f-- > 0;)
  {
    const Face &face = mesh.faces[f];
    const int from = face.depth_from();
    if (from == 0) continue;
    if (from == 3) return 1e10f;
    float lo = 1e30f, hi = -1e30f;
    for (int i = 0; i < face.corners(); i++)
    {
      const std::array<float, 3> &p = mesh.points[face.v[i]];
      const float *m = in.matrix;
      const float z = cut((p[0] * m[2]) + (p[1] * m[5]) + (p[2] * m[8]) + (m[11]));
      lo = std::min(lo, z), hi = std::max(hi, z);
    }
    return from == 1 ? lo : hi;
  }
  return in.depth_before;
}

}  // namespace model2
