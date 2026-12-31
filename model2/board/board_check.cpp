/* A Model 2 game's recompiled program on the board with nothing on screen: to check a program
 * and its board on any PC (docs/MODEL2_BOARD.md). Compiled with what the game's tools
 * generate: the program's code, and its TGP program's.
 *
 *   board_check [the options of check_script.h] [--interpret-tgp] [--out FOLDER]
 *               [--wav FILE]  (built with NICO_MODEL2_SOUND: the 2A-CRX's sound board runs too)
 *               [--scene] [--pictures FOLDER FIRST EVERY] [--back-pair-behind]
 *                             (built with NICO_MODEL2_PICTURES)
 *
 * Runs at full speed, then prints the board's report, how much was drawn and a hash of each
 * RAM. --dump writes the state to compare with model2/reference's, which takes the same
 * options; --interpret-tgp leaves the geometry program to the interpreter, as that one does;
 * --out writes the RAMs, one file each. --scene checks at every display list that the kit's list
 * of instances is all the board had (model2/reference/scene_check.h); --pictures draws the frame
 * FIRST and each EVERY after it as the board would (slow) into FOLDER, --back-pair-behind as
 * TilePlanes says. Built with -DRT_TRACE, --trace FROM TO prints the address
 * of each instruction of a range, as the reference's does. */
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include "check_script.h"
#include "dump_state.h"
#include "program.h"
#include "rom_file.h"
#include "tgp_native.h"
#ifdef NICO_MODEL2_SOUND
#include "sound_host.h"
#endif
#ifdef NICO_MODEL2_PICTURES
#include "board_picture.h"
#include "scene_check.h"
#endif

static uint64_t fnv1a(const std::vector<uint8_t> &v)
{
  uint64_t h = 0xcbf29ce484222325ull;
  for (uint8_t b : v) h = (h ^ b) * 0x100000001b3ull;
  return h;
}

#ifdef NICO_MODEL2_PICTURES
/* --scene and --pictures: MAME's geometry engine runs beside the game */
struct Pictures
{
  bool check_scene = false;
  const char *folder = nullptr;
  uint64_t first = 0, every = 0, written = 0;
  model2::BoardScene scene;
  BoardPicture board;
  std::unique_ptr<SceneCheck> check;

  bool wanted() const { return check_scene || folder; }
  bool start(const std::string &data)
  {
    if (!scene.load(data)) return false;
    board.start(scene.texture_rom, scene.polygon_rom);
    if (check_scene) check = std::make_unique<SceneCheck>(scene.texture_rom, scene.polygon_rom);
    return true;
  }
  void frame(const Model2Board &b)
  {
    if (check) check->watch(*board.video);
    if (board.vblank(b) && check) scene.vblank(b), check->compare(*board.video, scene.list);
    if (!folder || b.frames < first || (b.frames != first && (!every || (b.frames - first) % every))) return;
    board.draw();
    char name[32];
    snprintf(name, sizeof name, "/frame_%06llu.bmp", (unsigned long long)b.frames);
    written += board.save(std::string(folder) + name);
  }
  void report() const
  {
    printf("pictures: %llu written, %llu faults in the display lists\n", (unsigned long long)written, (unsigned long long)board.video->errors);
    if (!check) return;
    printf("scene: %llu lists read, %llu with no end, %llu commands not known\n", (unsigned long long)scene.lists, (unsigned long long)scene.unfinished,
           (unsigned long long)scene.display->unknown);
    check->report();
  }
};
#endif

int main(int argc, char **argv)
{
  CheckScript script;
  const char *out = nullptr;
  bool interpret_tgp = false;
#ifdef NICO_MODEL2_SOUND
  static SoundHost sound;   /* (over a megabyte, a whole stack on Windows) */
  const char *wav = nullptr;
#endif
#ifdef NICO_MODEL2_PICTURES
  static Pictures pictures;
#endif
  for (int i = 1; i < argc; i++)
  {
    const int taken = script.option(argc, argv, i);
    if (taken < 0) return 2;
    if (taken) continue;
    if (!strcmp(argv[i], "--interpret-tgp")) interpret_tgp = true;
    else if (!strcmp(argv[i], "--out") && i + 1 < argc) out = argv[++i];
#ifdef RT_TRACE
    else if (!strcmp(argv[i], "--trace") && i + 2 < argc)
    { rt_trace_from = strtoull(argv[++i], nullptr, 0); rt_trace_to = strtoull(argv[++i], nullptr, 0); }
#endif
#ifdef NICO_MODEL2_SOUND
    else if (!strcmp(argv[i], "--wav") && i + 1 < argc) wav = argv[++i];
#endif
#ifdef NICO_MODEL2_PICTURES
    else if (!strcmp(argv[i], "--scene")) pictures.check_scene = true;
    else if (!strcmp(argv[i], "--back-pair-behind")) pictures.board.back_pair_behind = true;
    else if (!strcmp(argv[i], "--pictures") && i + 3 < argc)
    { pictures.folder = argv[++i]; pictures.first = strtoull(argv[++i], nullptr, 0); pictures.every = strtoull(argv[++i], nullptr, 0); }
#endif
    else { printf("unknown option: %s\n", argv[i]); return 2; }
  }
  Model2Board &b = bus_board();
  if (!interpret_tgp) b.wiring.tgp_native = &tgp_native;
  if (!bus_load(script.image)) { printf("cannot read %s (the game's tools/romtool.py writes it from the ROM set)\n", script.image); return 1; }

  struct Frame
  {
    const CheckScript &script;
    uint64_t drawn = 0, last = 0;
#ifdef NICO_MODEL2_SOUND
    SoundHost *sound = nullptr;
#endif
#ifdef NICO_MODEL2_PICTURES
    Pictures *pictures = nullptr;
#endif
  } frame{script};
#ifdef NICO_MODEL2_SOUND
  if (wav && !sound.start(rom_file::folder_of(script.image), b, wav))
  { printf("cannot read sound_program.bin and sound_samples.bin beside %s, or write %s\n", script.image, wav); return 1; }
  frame.sound = &sound;
#endif
#ifdef NICO_MODEL2_PICTURES
  if (pictures.wanted())
  {
    if (!pictures.start(rom_file::folder_of(script.image))) { printf("cannot read textures.bin and polygons.bin beside %s\n", script.image); return 1; }
    frame.pictures = &pictures;
  }
#endif
  b.wiring.on_vblank = [](Model2Board &board, void *ctx) {
    Frame &f = *static_cast<Frame *>(ctx);
    if (board.geo_writes != f.last) f.drawn++, f.last = board.geo_writes;
#ifdef NICO_MODEL2_SOUND
    f.sound->catch_up(board);
    f.sound->drain();
#endif
#ifdef NICO_MODEL2_PICTURES
    if (f.pictures) f.pictures->frame(board);
#endif
    f.script.frame(board);
  };
  b.wiring.on_vblank_ctx = &frame;

  run_limit = script.steps;
  Ctx c;
  run_program(c);
  printf("run: %llu instructions, %llu frames, ip %08x fp %08x sp %08x intena %x\n",
         (unsigned long long)c.insns, (unsigned long long)b.frames, c.ip, c.r[FP], c.r[SP], b.intena);
  b.report();
  printf("3D lists sent in %llu of the frames\n", (unsigned long long)frame.drawn);
#ifdef NICO_MODEL2_SOUND
  sound.catch_up(b);
  sound.finish();
#endif
  bool good = true;
#ifdef NICO_MODEL2_PICTURES
  if (pictures.wanted()) pictures.report();
  if (pictures.check) good = pictures.check->lists && !pictures.check->objects_wrong && !pictures.check->lists_wrong;
#endif
  static const char *const NAMES[] = {"work", "buffer", "cpuctrl", "board", "texture0", "texture1", "tile", "char", "palette",
                                      "colorxlat", "backup1", "backup2", "luma"};
  static_assert(sizeof NAMES / sizeof NAMES[0] == size_t(Ram::COUNT), "one name for each Ram");
  for (size_t i = 0; i < size_t(Ram::COUNT); i++)
  {
    const std::vector<uint8_t> &ram = bus_ram(Ram(i));
    printf("%-10s %016llx\n", NAMES[i], (unsigned long long)fnv1a(ram));
    if (!out) continue;
    if (FILE *f = fopen((std::string(out) + "/" + NAMES[i] + ".bin").c_str(), "wb")) { fwrite(ram.data(), 1, ram.size(), f); fclose(f); }
  }
  if (script.dump) dump_state(script.dump, c.r, c.ac);
  return good ? 0 : 3;
}
