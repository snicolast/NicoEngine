#include "scene_check.h"
#include "mesh.h"
#include <algorithm>
#include <cstring>

using model2::DrawList;

SceneCheck::SceneCheck(const std::vector<uint16_t> &texture_rom, const std::vector<uint32_t> &polygon_rom)
  : again_(std::make_unique<BoardVideo>(texture_rom.data(), texture_rom.size(), polygon_rom.data(), polygon_rom.size()))
{
}

void SceneCheck::watch(BoardVideo &board)
{
  words_.clear(), ends_.clear();
  board.on_object = [](const std::vector<uint32_t> &words, void *ctx) {
    SceneCheck &c = *static_cast<SceneCheck *>(ctx);
    c.words_.insert(c.words_.end(), words.begin(), words.end());
    c.ends_.push_back(c.words_.size());
  };
  board.on_object_ctx = this;
}

/* the rasterizer's words of the whole list, from the list alone */
void SceneCheck::replay(const DrawList &list)
{
  BoardVideo &v = *again_;
  v.model2_3d_zclip_w(list.z_clip);
  v.raster_begin();
  const auto window = [&](const model2::Window &w) {
    const auto pair = [&](int x, int y) { v.raster_word(uint32_t(x & 0xfff) << 12 | uint32_t(y & 0xfff)); };
    v.raster_word(3);
    pair(w.viewport[0], w.viewport[1]), pair(w.viewport[2], w.viewport[3]);
    for (const auto &c : w.center) pair(c[0], c[1]);
  };
  const model2::Window none{};
  if (std::memcmp(&list.windows[0], &none, sizeof none) != 0) window(list.windows[0]);   /* (before any window the board cuts nothing) */
  size_t open = 0;
  const model2::RasterRam *given = nullptr;
  const auto until = [&](size_t which) { while (open < which) v.raster_window(), window(list.windows[++open]); };
  const auto settings = [&](size_t which, uint32_t ram, int32_t depth_adjust) {
    until(which);
    if (const model2::RasterRam *r = list.rams[ram].get(); r != given) v.raster_memory(r->texture, r->log), given = r;
    v.raster_word(8), v.raster_word(uint32_t(depth_adjust) >> 8);
  };
  size_t next = 0;
  const auto loose_before = [&](size_t instance) {
    for (; next < list.loose.size() && list.loose[next].before <= instance; next++)
    {
      const model2::Loose &l = list.loose[next];
      settings(l.window, l.ram, l.depth_adjust);
      for (uint32_t i = 0; i < l.words; i++) v.raster_word(list.loose_words[l.first_word + i]);
    }
  };
  for (size_t i = 0; i < list.instances.size(); i++)
  {
    loose_before(i);
    const model2::Instance &in = list.instances[i];
    settings(in.window, in.ram, in.depth_adjust);
    model2::board_words(in, list.setups[in.setup], ours_);
    for (const uint32_t w : ours_.words) v.raster_word(w);
  }
  loose_before(list.instances.size());
  until(list.windows.size() - 1);
}

static bool same_polygon(const BoardVideo::raster_state &a, const BoardVideo::raster_state &b, uint32_t i)
{
  const BoardVideo::polygon &p = a.poly_list[i], &q = b.poly_list[i];
  const auto next = [](const BoardVideo::raster_state &r, const BoardVideo::polygon &x) {
    return x.next ? static_cast<const BoardVideo::polygon *>(x.next) - r.poly_list : -1;
  };
  if (p.num_vertices != q.num_vertices || p.z != q.z || p.luma != q.luma || p.texlod != q.texlod || p.window != q.window ||
      std::memcmp(p.texheader, q.texheader, sizeof p.texheader) != 0 || std::memcmp(p.viewport, q.viewport, sizeof p.viewport) != 0 ||
      std::memcmp(p.center, q.center, sizeof p.center) != 0 || next(a, p) != next(b, q)) return false;
  for (int k = 0; k < p.num_vertices; k++)
    if (std::memcmp(&p.v[k].x, &q.v[k].x, sizeof p.v[k].x) != 0 || std::memcmp(&p.v[k].y, &q.v[k].y, sizeof p.v[k].y) != 0 ||
        std::memcmp(p.v[k].p.data(), q.v[k].p.data(), 3 * sizeof(float)) != 0) return false;
  return true;
}

bool SceneCheck::compare(const BoardVideo &board, const DrawList &list)
{
  lists++;
  bool good = true;
  const auto wrong = [&](uint64_t &count) { good = false; return count++ < 10; };

  if (ends_.size() != list.instances.size())
  {
    if (wrong(lists_wrong)) printf("scene check: list %llu has %zu objects, the kit read %zu\n", (unsigned long long)lists, ends_.size(), list.instances.size());
    return false;
  }
  for (size_t i = 0; i < ends_.size(); i++)
  {
    const model2::Instance &in = list.instances[i];
    model2::board_words(in, list.setups[in.setup], ours_);
    const uint32_t *theirs = words_.data() + (i ? ends_[i - 1] : 0);
    const size_t count = ends_[i] - (i ? ends_[i - 1] : 0);
    size_t at = 0;
    while (at < count && at < ours_.words.size() && ours_.words[at] == theirs[at]) at++;
    objects++, faces += std::min<size_t>(in.links, in.mesh->faces.size());
    models_in_ram += !in.in_rom(), textures_in_ram += ((in.texture_points | in.texture_headers) & 0x800000) != 0;
    if ((at < count || at < ours_.words.size()) && wrong(objects_wrong))
      printf("scene check: list %llu, object %zu (model %08x, mode %u): %zu words, the board's %zu; word %zu is %08x, the board's %08x\n",
             (unsigned long long)lists, i, in.model, in.mode, ours_.words.size(), count, at, at < ours_.words.size() ? ours_.words[at] : 0u, at < count ? theirs[at] : 0u);
  }

  replay(list);
  const BoardVideo::raster_state &a = board.raster(), &b = again_->raster();
  uint32_t i = 0;
  while (i < a.poly_list_index && i < b.poly_list_index && same_polygon(a, b, i)) i++;
  if ((i < a.poly_list_index || i < b.poly_list_index || a.min_z != b.min_z || a.max_z != b.max_z || a.cur_window != b.cur_window) && wrong(lists_wrong))
    printf("scene check: list %llu: %u polygons, the board's %u; the first %u the same; windows %u and %u\n",
           (unsigned long long)lists, b.poly_list_index, a.poly_list_index, i, b.cur_window, a.cur_window);

  for (const model2::Loose &l : list.loose) loose += l.polygons;
  setups += list.setups.size(), windows += list.windows.size() - 1, memories += list.rams.size();
  polygons += a.poly_list_index;
  most_objects = std::max<uint64_t>(most_objects, list.instances.size());
  most_polygons = std::max<uint64_t>(most_polygons, a.poly_list_index);
  return good;
}

void SceneCheck::report() const
{
  if (!lists) { printf("scene check: no lists\n"); return; }
  const double n = double(lists);
  printf("scene: %llu lists; a list: %.1f models (most %llu) of %.1f polygons in all, %.1f of them on the screen (most %llu), %.2f windows, %.2f light setups, %.2f memories\n",
         (unsigned long long)lists, objects / n, (unsigned long long)most_objects, faces / n, polygons / n, (unsigned long long)most_polygons, windows / n, setups / n, memories / n);
  printf("scene: %llu polygons with no model, %llu models in the board's RAM, %llu painted from the rasterizer's\n",
         (unsigned long long)loose, (unsigned long long)models_in_ram, (unsigned long long)textures_in_ram);
  printf("scene check: %llu objects and %llu lists differ from the board's\n", (unsigned long long)objects_wrong, (unsigned long long)lists_wrong);
}
