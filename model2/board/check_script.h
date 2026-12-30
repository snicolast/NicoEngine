/* The options that board_check and the reference interpreter (model2/reference) share, so both
 * can be given the same board and the same inputs and end in the same state:
 *   --image data/program.bin   --board 2a|original
 *   --steps N                  instructions to run
 *   --press FRAME COUNT NAME   a button held for COUNT frames: coin1 coin2 test service start1
 *                              start2 trigger1 trigger2
 *   --aim FRAME X Y            player 1's gun from a frame on: 0..1 from the top left of the
 *                              picture, outside of it off the screen; --aim2 player 2's
 *   --guns XMIN XMAX YMIN YMAX the game's calibration (GunRange) for both guns; --guns2, after
 *                              it, for player 2's alone
 *   --dump FILE                the state at the end (dump_state.h) */
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "bus.h"

struct CheckScript
{
  struct Press { uint64_t frame, count; int port; uint8_t bit; };
  struct Aim { uint64_t frame; float x, y; int player; };
  const char *image = "data/program.bin", *dump = nullptr;
  uint64_t steps = 1000000;
  std::vector<Press> presses;
  std::vector<Aim> aims;

  /* one of the options above at argv[i] (i is moved past its values): 1 taken, 0 not one of
   * them, -1 wrong (said why) */
  int option(int argc, char **argv, int &i)
  {
    const int left = argc - i - 1;
    const char *o = argv[i];
    if (!strcmp(o, "--image") && left >= 1) image = argv[++i];
    else if (!strcmp(o, "--dump") && left >= 1) dump = argv[++i];
    else if (!strcmp(o, "--steps") && left >= 1) steps = strtoull(argv[++i], nullptr, 0);
    else if (!strcmp(o, "--board") && left >= 1)
    {
      const char *which = argv[++i];
      if (!strcmp(which, "original")) bus_board().wiring.kind = Model2Kind::Original;
      else if (!strcmp(which, "2a")) bus_board().wiring.kind = Model2Kind::CRX2A;
      else { printf("--board: 2a or original\n"); return -1; }
    }
    else if ((!strcmp(o, "--guns") || !strcmp(o, "--guns2")) && left >= 4)
    {
      const GunRange r{atoi(argv[i + 1]), atoi(argv[i + 2]), atoi(argv[i + 3]), atoi(argv[i + 4])};
      bus_board().wiring.gun_range[1] = r;
      if (!o[6]) bus_board().wiring.gun_range[0] = r;
      i += 4;
    }
    else if (!strcmp(o, "--press") && left >= 3)
    {
      Press p{strtoull(argv[i + 1], nullptr, 0), strtoull(argv[i + 2], nullptr, 0), 0, 0};
      if (!button(argv[i + 3], p.port, p.bit)) { printf("unknown button %s\n", argv[i + 3]); return -1; }
      presses.push_back(p);
      i += 3;
    }
    else if ((!strcmp(o, "--aim") || !strcmp(o, "--aim2")) && left >= 3)
    {
      aims.push_back({strtoull(argv[i + 1], nullptr, 0), strtof(argv[i + 2], nullptr), strtof(argv[i + 3], nullptr), o[5] == '2' ? 1 : 0});
      i += 3;
    }
    else return 0;
    return 1;
  }

  /* at every vblank */
  void frame(Model2Board &b) const
  {
    b.in0 = b.in1 = 0xff;
    for (const Press &p : presses)
      if (b.frames >= p.frame && b.frames < p.frame + p.count) (p.port ? b.in1 : b.in0) &= uint8_t(~p.bit);
    for (const Aim &a : aims)
      if (b.frames >= a.frame) b.aim(a.player, a.x, a.y);
  }

private:
  static bool button(const char *name, int &port, uint8_t &bit)
  {
    static const struct { const char *name; int port; uint8_t bit; } names[] = {
      {"coin1", 0, Model2Board::COIN1}, {"coin2", 0, Model2Board::COIN2}, {"test", 0, Model2Board::TEST},
      {"service", 0, Model2Board::SERVICE}, {"start1", 0, Model2Board::START1}, {"start2", 0, Model2Board::START2},
      {"trigger1", 1, Model2Board::TRIGGER1}, {"trigger2", 1, Model2Board::TRIGGER2}};
    for (auto &n : names) if (!strcmp(name, n.name)) { port = n.port; bit = n.bit; return true; }
    return false;
  }
};
