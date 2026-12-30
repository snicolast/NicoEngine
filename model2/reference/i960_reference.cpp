/* The reference a game's recompiled program is compared with: the same program run by MAME's
 * i960 interpreter (i960_core.cpp, BSD-3-Clause) on the same memory map and devices (bus.h).
 * Given the same options for the same number of instructions, this and board_check write the
 * same state: registers and every byte of RAM (docs/MODEL2_BOARD.md).
 *
 *   i960_reference [the options of check_script.h] [--regs] [--trace FROM TO]
 *
 * --regs prints the registers before every instruction (with a small --steps) and --trace the
 * address of each instruction of a range, as a program built with -DRT_TRACE does. */
#include "mame_stub.h"
#include "i960.h"
#include "check_script.h"
#include "dump_state.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

void i960_fatalerror(const char *fmt, ...)
{
  va_list ap;
  va_start(ap, fmt);
  printf("\ni960 core: ");
  vprintf(fmt, ap);
  va_end(ap);
  fflush(stdout);
  exit(1);
}

static void print_regs(i960_cpu_device &cpu, uint64_t step)
{
  printf("%6llu  pc=%08x ip=%08x ac=%08x  r0..r3=%08x %08x %08x %08x  sp=%08x fp=%08x\n", (unsigned long long)step, cpu.harness_pc(),
         cpu.harness_ip(), cpu.harness_ac(), cpu.harness_reg(0), cpu.harness_reg(1), cpu.harness_reg(2), cpu.harness_reg(3),
         cpu.harness_reg(I960_SP), cpu.harness_reg(I960_FP));
}

int main(int argc, char **argv)
{
  CheckScript script;
  bool regs = false;
  uint64_t trace_from = 1, trace_to = 0;
  for (int i = 1; i < argc; i++)
  {
    const int taken = script.option(argc, argv, i);
    if (taken < 0) return 2;
    if (taken) continue;
    if (!strcmp(argv[i], "--regs")) regs = true;
    else if (!strcmp(argv[i], "--trace") && i + 2 < argc)
    { trace_from = strtoull(argv[++i], nullptr, 0); trace_to = strtoull(argv[++i], nullptr, 0); }
    else { printf("unknown option: %s\n", argv[i]); return 2; }
  }
  if (!bus_load(script.image)) { printf("cannot read %s (the game's tools/romtool.py writes it from the ROM set)\n", script.image); return 1; }

  machine_config mc;
  i80960ka_device cpu(mc, "maincpu", nullptr, 0);
  cpu.harness_start();
  cpu.harness_reset();
  if (regs)
  {
    for (uint64_t i = 0; i < script.steps; i++) { print_regs(cpu, i); cpu.harness_run(1); }
    return 0;
  }

  /* One instruction at a time. The devices tick at taken backward branches, the points where
   * the recompiled code polls, so both see every interrupt at the same instruction; and the
   * run stops at the first such branch at or after `steps`, as the recompiled one does. */
  Model2Board &b = bus_board();
  b.wiring.clock = &cpu.m_insns;
  b.wiring.on_vblank = [](Model2Board &board, void *s) { static_cast<const CheckScript *>(s)->frame(board); };
  b.wiring.on_vblank_ctx = &script;
  static FILE *ev = getenv("EVENT_LOG") ? fopen(getenv("EVENT_LOG"), "w") : nullptr;   /* debugging aid (program.cpp) */
  for (;;)
  {
    const uint64_t before = cpu.harness_insns();
    cpu.harness_run(1);                             /* may only enter an interrupt handler */
    if (cpu.harness_insns() == before) cpu.harness_run(1);
    const uint64_t done = cpu.harness_insns();
    const uint32_t ip = cpu.harness_pip(), op = bus_peek32(ip) >> 24;
    if (done >= trace_from && done <= trace_to) printf("%llu %08x\n", (unsigned long long)done, ip);
    const bool branch = op == 0x08 || (op >= 0x10 && op <= 0x17) || (op >= 0x30 && op <= 0x3f);
    const bool back = branch && cpu.harness_ip() <= ip;
    if (!back) continue;
    if (done >= script.steps) { printf("stopped after %llu instructions\n", (unsigned long long)done); break; }
    if (done < b.next_event()) continue;
    if (ev) fprintf(ev, "%llu %08x\n", (unsigned long long)done, cpu.harness_ip());
    b.advance(done);
    for (int l = 0; l < 4; l++)
    {
      if (b.dropped & (1 << l)) cpu.harness_set_input(l, 0);
      cpu.harness_set_input(l, b.line(l));
    }
    b.dropped = 0;
  }
  printf("frames %llu, intena %x\n", (unsigned long long)b.frames, b.intena);
  b.report();
  print_regs(cpu, script.steps);
  if (script.dump)
  {
    uint32_t r[32];
    for (int i = 0; i < 32; i++) r[i] = cpu.harness_reg(i);
    dump_state(script.dump, r, cpu.harness_ac());
  }
  return 0;
}
