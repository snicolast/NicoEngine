/* What the recompiled program asks of what it runs on (i960_rt.h): memory, events and the IAC
 * messages; and its run from the reset (program.h). */
#include "program.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include "bus.h"

uint64_t run_limit = ~0ull;

uint32_t mem_read(uint32_t a, int bytes) { return bus_read(a, bytes); }
void mem_write(uint32_t a, uint32_t v, int bytes) { bus_write(a, v, bytes); }

#ifdef RT_TRACE
uint64_t rt_trace_from = ~0ull, rt_trace_to = 0;
void rt_trace(Ctx &c, uint32_t a) { printf("%llu %08x\n", (unsigned long long)c.insns, a); }
#endif

namespace {
struct Stop {};
struct Reinit { uint32_t sat, prcb, ip; };
}

void rt_event(Ctx &c, uint32_t to)
{
  if (c.insns >= run_limit) throw Stop{};
  c.ip = to;
  Model2Board &b = bus_board();
  static FILE *ev = getenv("EVENT_LOG") ? fopen(getenv("EVENT_LOG"), "w") : nullptr;   /* debugging aid */
  if (ev) fprintf(ev, "%llu %08x\n", (unsigned long long)c.insns, to);
  b.advance(c.insns);
  for (int l = 0; l < 4; l++) { if (b.dropped & (1 << l)) rt_set_input(c, l, 0); rt_set_input(c, l, b.line(l)); }
  b.dropped = 0;
  rt_check_immediate(c);
  c.next_event = std::min<uint64_t>(b.next_event(), run_limit);
  c.ip = to;
}

void rt_synmov(Ctx &c, uint32_t dst, uint32_t src, int words)
{
  if (words == 4 && dst == 0xff000010)            /* IAC message (MAME send_iac) */
  {
    uint32_t m[4] = {rd32(src), rd32(src + 4), rd32(src + 8), rd32(src + 12)};
    if ((m[0] >> 24) == 0x93) throw Reinit{m[1], m[2], m[3]};
    return;
  }
  if (words == 1 && dst == 0xff000004) { c.icr = rd32(src); return; }   /* interrupt control register */
  for (int i = 0; i < words; i++) wr32(dst + 4 * i, rd32(src + 4 * i));
}

void run_program(Ctx &c)
{
  c = Ctx();                                      /* MAME device_reset */
  c.sat = rd32(0); c.prcb = rd32(4); c.ip = rd32(12);
  c.r[FP] = rd32(c.prcb + 24); c.r[SP] = c.r[FP] + 64;
  c.next_event = std::min<uint64_t>(bus_board().next_event(), run_limit);
  bus_board().wiring.clock = &c.insns;
  bus_board().wiring.notify = &c.next_event;
  for (;;)
  {
    try { rt_dispatch(c, c.ip, 0); printf("returned to the top with ip %08x\n", c.ip); break; }
    catch (Stop &) { break; }
    catch (Reinit &r) { c.sat = r.sat; c.prcb = r.prcb; c.ip = r.ip; printf("IAC reinit -> %08x\n", r.ip); }
  }
}
