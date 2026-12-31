// license:BSD-3-Clause
// copyright-holders:R. Belmont, Olivier Galibert, ElSemi, Angelo Salese, Matthew Daniels
/* The reference for a Model 2 picture: MAME's geometry engine and 3D rasterizer, on this thread
 * and with nothing of a PC edition in it (board_video.cpp says what changes). It draws what the
 * board would and it is slow: model2/scene and what draws from it are compared with this one.
 *
 * It reads the machine's memory as MAME keeps it: point the m_ pointers at it, then geo_parse()
 * at every vblank that starts a frame and render_polygons() to draw the list it read. */
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

struct BoardVideo
{
  using u8 = uint8_t; using u16 = uint16_t; using u32 = uint32_t; using s32 = int32_t;

  static constexpr int WIDTH = 496, HEIGHT = 384;        /* the picture */
  static constexpr int MAX_POLYGONS = 32768;
  /* NicoEngine: MAME has room for 8, what four planes leave of a quad; of one whose sides cross
   * each other they can leave more (each plane, half as many again) */
  static constexpr int MAX_CORNERS = 20;

  /* words of 0 kept after each memory the two engines read, more than one command or polygon takes: 0 ends a strip */
  static constexpr u32 PAST_THE_END = 64;
  struct poly_vertex                                     /* MAME poly_manager vertex_t, 3 parameters used */
  {
    float x = 0, y = 0;
    std::array<float, 4> p{};
    poly_vertex() = default;
    poly_vertex(float x_, float y_) : x(x_), y(y_) {}
  };
  struct rectangle
  {
    int min_x = 0, max_x = 0, min_y = 0, max_y = 0;
    rectangle() = default;
    rectangle(int a, int b, int c, int d) : min_x(a), max_x(b), min_y(c), max_y(d) {}
    rectangle &operator&=(const rectangle &o)
    {
      if (min_x < o.min_x) min_x = o.min_x;
      if (min_y < o.min_y) min_y = o.min_y;
      if (max_x > o.max_x) max_x = o.max_x;
      if (max_y > o.max_y) max_y = o.max_y;
      return *this;
    }
  };
  struct extent_param { float start, dpdx; };
  struct extent_t { int startx, stopx; extent_param param[3]; };

  struct plane { poly_vertex normal; float distance = 0; };
  struct texture_parameter { float diffuse = 0, ambient = 0; u32 specular_control = 0; float specular_scale = 0; };
  struct polygon
  {
    void *next = nullptr;
    poly_vertex v[MAX_CORNERS];
    u8 num_vertices = 3;
    u16 z = 0;
    u16 texheader[4] = {0, 0, 0, 0};
    u8 luma = 0;
    s32 texlod = 0;
    int16_t viewport[4] = {0, 0, 0, 0};
    int16_t center[2] = {0, 0};
    u8 window = 0;
  };
  struct quad_m2
  {
    poly_vertex v[4];
    u16 z = 0;
    u16 texheader[4] = {0, 0, 0, 0};
    u8 luma = 0;
    s32 texlod = 0;
  };
  struct raster_state
  {
    u16 const *texture_rom = nullptr;
    u32 texture_rom_mask = 0;
    int16_t viewport[4] = {0, 0, 0, 0};
    int16_t center[4][2] = {};
    u16 center_sel = 0;
    u32 reverse = 0;
    s32 z_adjust = 0;
    float polygon_z = 0;
    u8 master_z_clip = 0;
    u32 cur_command = 0;
    u32 command_buffer[32] = {};
    u32 command_index = 0;
    polygon poly_list[MAX_POLYGONS];
    u32 poly_list_index = 0;
    polygon *poly_sorted_list[0x10000] = {};
    u16 min_z = 0, max_z = 0;
    u16 texture_ram[0x10000 + PAST_THE_END] = {};
    u8 log_ram[0x8000] = {};
    u8 cur_window = 0;
    plane clip_plane[4][4];
  };
  struct geo_state
  {
    raster_state *raster = nullptr;
    u32 mode = 0;
    u32 const *polygon_rom = nullptr;
    u32 polygon_rom_mask = 0;
    u32 mesh_begin = 0x30100, mesh_current = 0x30100;
    u32 mesh_texture_start = 0x80c000, mesh_texture_begin = 0x80c000, mesh_texture_next = 0x80c000, mesh_texture_end = 0x80c000;
    u32 mesh_mode = 0;
    u32 mesh_uv[0x8000]{};
    float matrix[12] = {};
    poly_vertex focus, light;
    float lod = 0;
    float coef_table[32] = {};
    texture_parameter texture_parameters[32];
    u32 polygon_ram0[0x8000 + PAST_THE_END] = {};
    u32 polygon_ram1[0x8000 + PAST_THE_END] = {};
    BoardVideo *state = nullptr;
  };
  struct m2_poly_extra_data
  {
    BoardVideo *state;
    u32 lumabase, colorbase;
    u8 checker;
    u32 *texsheet[2];
    u32 texwidth, texheight, texx, texy;
    u8 texwrapx, texwrapy, texmirrorx, texmirrory, utex, utexminlod;
    u32 utexx, utexy;
    s32 texlod;
    u8 luma;
  };

  /* ---- the machine's memory ---- */
  const u32 *m_bufferram = nullptr;      /* 0x8000 words */
  u32 *m_textureram0 = nullptr;          /* 0x80000 words each, packed as MAME's tex0_w and tex1_w do */
  u32 *m_textureram1 = nullptr;
  const u16 *m_palram = nullptr;         /* 0x2000 words */
  const u16 *m_colorxlat = nullptr;      /* 0x6000 words */
  const u8 *m_lumaram = nullptr;         /* 0x8000 bytes */
  u32 m_geo_read_start_address = 0;
  bool m_geo_mesh = false;               /* MAME sets it for one 2B or 2C game's geometry program */

  u8 m_gamma_table[256]{};
  int16_t m_crtc_xoffset = 0, m_crtc_yoffset = 0, m_xoffs = 90, m_yoffs = -8;
  bool m_render_done = false;
  uint64_t errors = 0;                   /* what MAME logs or stops the machine for */

  /* texture_rom: 16-bit words; polygon_rom: 32-bit words; both sizes powers of two */
  BoardVideo(const u16 *texture_rom, size_t texture_words, const u32 *polygon_rom, size_t polygon_words);
  ~BoardVideo();
  void horizontal_sync_w(u16 data);
  void vertical_sync_w(u16 data);
  void model2_3d_zclip_w(u32 data);
  void geo_parse();
  void render_polygons();                /* the list geo_parse read, once (m_render_done) */
  /* what it drew: rows of 512 pixels, 0xAARRGGBB, nothing where filled() is 0 */
  const std::vector<u32> &drawn() const { return m_destmap; }
  const std::vector<u8> &filled() const { return m_fillmap; }
  /* Optional ownership for the reference viewport. Set before geo_parse().
   * A filled pixel from a loose polygon has no object. */
  bool record_objects = false;
  int object_at(int x, int y) const {
    if (!record_objects || !m_render_done || m_owner.empty() ||
        x < 0 || y < 0 || x >= WIDTH || y >= HEIGHT) return -1;
    return m_owner[size_t(y) * 512 + x];
  }
  const raster_state &raster() const { return *m_raster; }

  /* called after each object of the list with the words the geometry engine gave the rasterizer
   * for it (NicoEngine: what model2/scene's own have to be) */
  void (*on_object)(const std::vector<u32> &words, void *ctx) = nullptr;
  void *on_object_ctx = nullptr;

  /* the rasterizer alone, for a list that comes as its words (NicoEngine: scene_check.h): a list
   * begins, the next window, its memory (0x10000 and 0x8000 of each), and a word */
  void raster_begin() { render_frame_start(); }
  void raster_window() { m_raster->cur_window++; }
  void raster_memory(const u16 *texture, const u8 *log);
  void raster_word(u32 word) { model2_3d_push(m_raster.get(), word); }

private:
  std::unique_ptr<raster_state> m_raster;
  std::unique_ptr<geo_state> m_geo;
  std::vector<u32> m_destmap;            /* 512 x 512 */
  std::vector<u8> m_fillmap;
  std::vector<int> m_polygon_object, m_owner;
  int m_next_object = 0, m_drawing = -1;
  m2_poly_extra_data m_extra{};
  std::vector<u32> m_object_words, *m_words = nullptr;
  std::vector<u16> m_texture_rom;
  std::vector<u32> m_polygon_rom, m_list;   /* the ROMs and the buffer RAM of the last list, with PAST_THE_END */
  using scanline_fn = void (BoardVideo::*)(int32_t, const extent_t &, const m2_poly_extra_data &, int);
  scanline_fn m_render_callbacks[4];

  void render_frame_start();
  void model2_3d_render(polygon *poly, const rectangle &cliprect);
  void raster_polygon(const rectangle &clip, scanline_fn fn, const poly_vertex *v, int n);
  template <bool Translucent> void draw_scanline_solid(int32_t scanline, const extent_t &extent, const m2_poly_extra_data &object, int threadid);
  template <bool Translucent> void draw_scanline_tex(int32_t scanline, const extent_t &extent, const m2_poly_extra_data &object, int threadid);
  template <bool Translucent> u32 fetch_bilinear_texel(const m2_poly_extra_data &object, s32 miplevel, s32 fu, s32 fv);
  static u16 get_texel(u32 base_x, u32 base_y, int x, int y, const u32 *sheet);

  u32 geo_left(const u32 *input) const { const auto at = input - m_list.data(); return at < 0x8000 ? u32(0x8000 - at) : 0; }
  const u32 *geo_process_command(geo_state &geo, u32 opcode, const u32 *input, bool *end_code);
  const u32 *geo_nop(geo_state &geo, u32 opcode, const u32 *input);
  const u32 *geo_object_data(geo_state &geo, u32 opcode, const u32 *input);
  const u32 *geo_direct_data(geo_state &geo, u32 opcode, const u32 *input);
  const u32 *geo_window_data(geo_state &geo, u32 opcode, const u32 *input);
  const u32 *geo_texture_data(geo_state &geo, u32 opcode, const u32 *input);
  const u32 *geo_polygon_data(geo_state &geo, u32 opcode, const u32 *input);
  const u32 *geo_texture_parameters(geo_state &geo, u32 opcode, const u32 *input);
  const u32 *geo_mode(geo_state &geo, u32 opcode, const u32 *input);
  const u32 *geo_zsort_mode(geo_state &geo, u32 opcode, const u32 *input);
  const u32 *geo_focal_distance(geo_state &geo, u32 opcode, const u32 *input);
  const u32 *geo_light_source(geo_state &geo, u32 opcode, const u32 *input);
  const u32 *geo_matrix_write(geo_state &geo, u32 opcode, const u32 *input);
  const u32 *geo_mesh_mode(geo_state &geo, u32 opcode, const u32 *input);
  const u32 *geo_mesh_draw(geo_state &geo, u32 opcode, const u32 *input);
  const u32 *geo_mesh_flush(geo_state &geo, u32 opcode, const u32 *input);
  const u32 *geo_translate_write(geo_state &geo, u32 opcode, const u32 *input);
  const u32 *geo_data_mem_push(geo_state &geo, u32 opcode, const u32 *input);
  const u32 *geo_test(geo_state &geo, u32 opcode, const u32 *input);
  const u32 *geo_end(geo_state &geo, u32 opcode, const u32 *input);
  const u32 *geo_dummy(geo_state &geo, u32 opcode, const u32 *input);
  const u32 *geo_log_data(geo_state &geo, u32 opcode, const u32 *input);
  const u32 *geo_lod(geo_state &geo, u32 opcode, const u32 *input);
  const u32 *geo_code_upload(geo_state &geo, u32 opcode, const u32 *input);
  const u32 *geo_code_jump(geo_state &geo, u32 opcode, const u32 *input);
  void geo_parse_np_ns(geo_state &geo, const u32 *input, u32 count);
  void geo_parse_np_s(geo_state &geo, const u32 *input, u32 count);
  void geo_parse_nn_ns(geo_state &geo, const u32 *input, u32 count);
  void geo_parse_nn_s(geo_state &geo, const u32 *input, u32 count);
  void model2_3d_push(raster_state *raster, u32 input);
  template <unsigned NumVerts> void model2_3d_process_polygon(raster_state *raster, u32 attr);
  inline void model2_3d_project(polygon *poly);
  inline u16 float_to_zval(float floatval, s32 z_adjust);
  inline bool check_culling(raster_state *raster, u32 attr, float min_z, float max_z);
};
