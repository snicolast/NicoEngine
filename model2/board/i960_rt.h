/* Runtime for a Model 2 game's recompiled i960 program (tools/model2/recomp.py).
 *
 * The CPU state lives in Ctx. Semantics follow MAME's i960 core
 * (src/devices/cpu/i960/i960.cpp, BSD-3-Clause, Farfetch'd and R. Belmont):
 * the local register cache (do_call / do_ret), condition codes in AC bits 0-2,
 * single-precision values computed in double and stored back as float.
 * Memory goes through mem_read / mem_write (program.cpp).
 *
 * The functions a game's hooks call (its tools/model2_game.py, BEFORE) are declared by the
 * game in a header of its own, game_hooks.h, that this one includes at its end. */
#pragma once
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include "model2_burst.h"

enum { PFP = 0, SP = 1, RIP = 2, G14 = 30, FP = 31 };
enum { RCACHE_SIZE = 4 };

struct Ctx
{
  uint32_t r[32] = {};
  uint32_t ac = 0, pc = 0x001f2002, ip = 0;
  uint32_t sat = 0, prcb = 0;
  double fp[4] = {};
  uint32_t rcache[RCACHE_SIZE][16] = {};
  uint32_t rcache_frame[RCACHE_SIZE] = {};
  int rcache_pos = 0;
  uint32_t icr = 0xff000000;
  int irq_line_state[4] = {};
  int immediate_irq = 0, immediate_vector = 0, immediate_pri = 0;
  uint64_t insns = 0;          /* instructions executed, counted per block */
  uint64_t next_event = ~0ull; /* rt_event is called at back branches once insns reach this */
};

/* ---- what the program asks for (program.cpp, bus.cpp) ---- */
uint32_t mem_read(uint32_t a, int bytes);
void mem_write(uint32_t a, uint32_t v, int bytes);

using GenFn = void (*)(Ctx &);
GenFn rt_lookup(uint32_t addr);            /* generated: address -> function, or nullptr */
[[noreturn]] void rt_missing(Ctx &c, uint32_t target, uint32_t from);
/* the game's: called with the reason before the process ends (a message for the player) */
extern void (*rt_missing_hook)(const char *message);
void rt_event(Ctx &c, uint32_t at);
void rt_synmov(Ctx &c, uint32_t dst, uint32_t src, int words);
void rt_flushreg(Ctx &c);
void rt_ret(Ctx &c);
/* interrupts (MAME execute_set_input, check_immediate_irqs, check_pending_irqs, take_interrupt) */
void rt_set_input(Ctx &c, int line, int state);
void rt_check_immediate(Ctx &c);
void rt_check_pending(Ctx &c);

/* ---- memory (unaligned accesses go byte by byte, as in MAME) ----
 * Plain ROM and RAM straight from the bus's page table (bus.h), the rest through
 * mem_read / mem_write: the same bytes, without two calls for each one */
extern const uint8_t *rt_read_page[0x10000];
extern uint8_t *rt_write_page[0x10000];
inline uint32_t rd8(uint32_t a)
{
  if (const uint8_t *p = rt_read_page[a >> 16]) return p[a & 0xffff];
  return mem_read(a, 1) & 0xff;
}
inline uint32_t rd16(uint32_t a)
{
  if (a & 1) return rd8(a) | (rd8(a + 1) << 8);
  if (const uint8_t *p = rt_read_page[a >> 16]) { p += a & 0xffff; return uint32_t(p[0]) | uint32_t(p[1]) << 8; }
  return mem_read(a, 2) & 0xffff;
}
inline uint32_t rd32(uint32_t a)
{
  if (a & 3) return rd8(a) | (rd8(a + 1) << 8) | (rd8(a + 2) << 16) | (rd8(a + 3) << 24);
  if (const uint8_t *p = rt_read_page[a >> 16])
  { p += a & 0xffff; return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
  return mem_read(a, 4);
}
inline void wr8(uint32_t a, uint32_t v)
{
  if (uint8_t *p = rt_write_page[a >> 16]) { p[a & 0xffff] = uint8_t(v); return; }
  mem_write(a, v & 0xff, 1);
}
inline void wr16(uint32_t a, uint32_t v)
{
  if (a & 1) { wr8(a, v); wr8(a + 1, v >> 8); return; }
  if (uint8_t *p = rt_write_page[a >> 16]) { p += a & 0xffff; p[0] = uint8_t(v); p[1] = uint8_t(v >> 8); return; }
  mem_write(a, v & 0xffff, 2);
}
inline void wr32(uint32_t a, uint32_t v)
{
  if (a & 3) { wr8(a, v); wr8(a + 1, v >> 8); wr8(a + 2, v >> 16); wr8(a + 3, v >> 24); return; }
  if (uint8_t *p = rt_write_page[a >> 16])
  { p += a & 0xffff; p[0] = uint8_t(v); p[1] = uint8_t(v >> 8); p[2] = uint8_t(v >> 16); p[3] = uint8_t(v >> 24); return; }
  mem_write(a, v, 4);
}
/* ldl/ldt/ldq and stl/stt/stq: the address only advances inside burst regions */
inline void ldn(Ctx &c, uint32_t a, int reg, int n)
{
  for (int i = 0; i < n; i++) { bool b = model2_burst(a); c.r[reg + i] = rd32(a); if (b) a += 4; }
}
inline void stn(Ctx &c, uint32_t a, int reg, int n)
{
  for (int i = 0; i < n; i++) { bool b = model2_burst(a); wr32(a, c.r[reg + i]); if (b) a += 4; }
}

/* ---- condition codes ---- */
inline void cmp_s(Ctx &c, int32_t a, int32_t b) { c.ac = (c.ac & ~7u) | (a < b ? 4 : a == b ? 2 : 1); }
inline void cmp_u(Ctx &c, uint32_t a, uint32_t b) { c.ac = (c.ac & ~7u) | (a < b ? 4 : a == b ? 2 : 1); }
/* concmpi, concmpo: the second half of a range check. Nothing is compared, and the condition
 * stays, when the comparison before it gave "less" */
inline void concmp_s(Ctx &c, int32_t a, int32_t b) { if (!(c.ac & 4)) c.ac = (c.ac & ~7u) | (a <= b ? 2 : 1); }
inline void concmp_u(Ctx &c, uint32_t a, uint32_t b) { if (!(c.ac & 4)) c.ac = (c.ac & ~7u) | (a <= b ? 2 : 1); }
inline void cmp_d(Ctx &c, double a, double b)
{
  c.ac &= ~7u;
  if (a < b) c.ac |= 4; else if (a == b) c.ac |= 2; else if (a > b) c.ac |= 1;
}

/* ---- floating point (MAME get_1_rif / set_rif) ---- */
inline double as_f(uint32_t v) { return std::bit_cast<float>(v); }
inline uint32_t f_bits(double d) { return std::bit_cast<uint32_t>(float(d)); }
inline double as_d(uint32_t low, uint32_t high) { return std::bit_cast<double>(uint64_t(high) << 32 | low); }
inline void set_l(Ctx &c, int r, uint64_t v) { c.r[r] = uint32_t(v); c.r[(r + 1) & 31] = uint32_t(v >> 32); }
inline void set_d(Ctx &c, int r, double d) { set_l(c, r, std::bit_cast<uint64_t>(d)); }
inline double fplit(const Ctx &c, int idx) { return idx < 4 ? c.fp[idx] : idx == 0x16 ? 1.0 : 0.0; }
inline double round_to_int(const Ctx &c, double v)
{
  switch ((c.ac >> 30) & 3) { case 0: return std::round(v); case 1: return std::floor(v);
                              case 2: return std::ceil(v); default: return std::trunc(v); }
}

/* An extended real in three registers: 64 bits of fraction with its integer bit, then the sign
 * and 15 bits of exponent (movre, with which a program saves fp0-fp3 and brings them back) */
using RealWords = std::array<uint32_t, 3>;
RealWords real_words(double v);
double real_value(const RealWords &w);

/* ---- the less common whole number instructions ---- */
inline uint32_t rt_scanbit(Ctx &c, uint32_t v)            /* the highest bit that is set, or ~0; spanbit gives it ~v */
{
  c.ac = (c.ac & ~7u) | (v ? 2 : 0);
  return v ? 31u - uint32_t(std::countl_zero(v)) : 0xffffffffu;
}
inline uint32_t rt_carry(Ctx &c, uint32_t a, uint32_t b)  /* a + b + the carry; condition code: 0, carry, overflow */
{
  const uint64_t r = uint64_t(a) + b + ((c.ac >> 1) & 1);
  c.ac = (c.ac & ~7u) | (uint32_t(r >> 32) << 1) | (((uint32_t(r) ^ a) & (uint32_t(r) ^ b)) >> 31);
  return uint32_t(r);
}
inline uint32_t rt_addc(Ctx &c, uint32_t t1, uint32_t t2) { return rt_carry(c, t2, t1); }
inline uint32_t rt_subc(Ctx &c, uint32_t t1, uint32_t t2) { return rt_carry(c, t2, ~t1); }
inline void rt_scanbyte(Ctx &c, uint32_t a, uint32_t b)   /* is any byte the same in both? */
{
  const uint32_t x = a ^ b;
  c.ac = (c.ac & ~7u) | (!(x & 0xff000000) || !(x & 0xff0000) || !(x & 0xff00) || !(x & 0xff) ? 2 : 0);
}
inline void rt_dmovt(Ctx &c, uint32_t v)                  /* is its low byte a digit's character? */
{
  c.ac = (c.ac & ~7u) | ((v & 0xff) < 0x30 || (v & 0xff) > 0x39 ? 2 : 0);
}

/* ---- calls (MAME do_call / do_ret_0) ---- */
inline void rt_call(Ctx &c, uint32_t ret_ip, int type = 0, uint32_t stack = 0)
{
  c.r[RIP] = ret_ip;
  if (c.rcache_pos >= RCACHE_SIZE)
  {
    uint32_t f = c.r[FP] & ~0x3fu;
    for (int i = 0; i < 16; i++) wr32(f + 4 * i, c.r[i]);
  }
  else
  {
    for (int i = 0; i < 16; i++) c.rcache[c.rcache_pos][i] = c.r[i];
    c.rcache_frame[c.rcache_pos] = c.r[FP] & ~0x3fu;
  }
  c.rcache_pos++;
  c.r[PFP] = (c.r[FP] & ~7u) | uint32_t(type);
  if (type == 7) c.r[SP] = stack;                 /* interrupts run on the passed-in stack */
  c.r[FP] = (c.r[SP] + 63) & ~63u;
  c.r[SP] = c.r[FP] + 64;
}

inline void rt_ret0(Ctx &c)
{
  c.r[FP] = c.r[PFP] & ~0x3fu;
  c.rcache_pos--;
  if (c.rcache_pos >= RCACHE_SIZE || c.rcache_pos < 0)
  {
    for (int i = 0; i < 16; i++) c.r[i] = rd32(c.r[FP] + 4 * i);
    if (c.rcache_pos < 0) c.rcache_pos = 0;
  }
  else
    for (int i = 0; i < 16; i++) c.r[i] = c.rcache[c.rcache_pos][i];
  c.ip = c.r[RIP];
}

/* Calls a generated function by address; the callee leaves in c.ip where to go next. */
inline void rt_dispatch(Ctx &c, uint32_t target, uint32_t from)
{
  GenFn f = rt_lookup(target);
  if (!f) rt_missing(c, target, from);
  f(c);
}

/* counts one instruction; with -DRT_TRACE it also prints its address inside a window */
#ifdef RT_TRACE
extern uint64_t rt_trace_from, rt_trace_to;
void rt_trace(Ctx &c, uint32_t a);
#define I(a) do { c.insns++; if (c.insns >= rt_trace_from && c.insns <= rt_trace_to) rt_trace(c, (a)); } while (0)
#else
#define I(a) (c.insns++)
#endif

/* at a taken back branch: `to` is where execution continues (the interrupted IP) */
#define POLL(c, to) do { if ((c).insns >= (c).next_event) rt_event((c), (to)); } while (0)

#if __has_include("game_hooks.h")
#include "game_hooks.h"
#endif
