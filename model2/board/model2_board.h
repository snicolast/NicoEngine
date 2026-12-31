/* A Model 2 board around its CPU: interrupt controller, timers, the geometry processor, the
 * players' inputs and the UART to the sound board. Shared by the reference interpreter and the
 * recompiled code so both see exactly the same devices.
 *
 * Two boards of the family, which differ in how the inputs arrive and in the RAM at 0x200000
 * (bus.h): the 2A-CRX reads them from an I/O chip (315-5649), the original Model 2 from an I/O
 * board with its own Z80, through a RAM both share.
 *
 * Time is counted in executed instructions. CYCLES_PER_INSN turns that into 25 MHz
 * cycles for the timers and the frame rate; it is an approximation of the i960KB
 * average, not a measured figure.
 *
 * Source for every register: MAME src/mame/sega/model2.cpp (timers_r/w, irq_*, screen_vblank)
 * and src/mame/sega/315_5649.cpp (read/write). BSD-3-Clause (LICENSE-MAME.txt). */
#pragma once
#include <cstdint>
#include "eeprom93c46.h"
#include "model2_tgp.h"

enum class Model2Kind { Original, CRX2A };

/* The values a player's gun gives over the 4:3 screen, from the left and the top: each game
 * calibrates its own (MAME's PORT_MINMAX of its P1_X, P1_Y...). 10 bits */
struct GunRange { int x_min = 0, x_max = 1023, y_min = 0, y_max = 1023; };

struct Model2Board
{
  static constexpr uint64_t CPU_HZ = 25000000, CYCLES_PER_INSN = 2;
  static constexpr double FRAME_HZ = 57.52;   /* 496x384, 16 MHz pixel clock, 656x424 total */

  /* What the host connects to the board. It is not the board's state: power_on() keeps it */
  struct Wiring
  {
    Model2Kind kind = Model2Kind::CRX2A;       /* set before bus_load() */
    GunRange gun_range[2];                     /* of each player; set before bus_load() */
    /* the host's instruction counter, so timer reads and writes see the exact time, and where
     * the host keeps its next event point (lowered when a timer starts) */
    const uint64_t *clock = nullptr;
    uint64_t *notify = nullptr;
    uint8_t *bufferram = nullptr;              /* the geometrizer's buffer RAM, 0x20000 bytes (bus.cpp) */
    const uint8_t *tgp_tables = nullptr;       /* tgp_tables.bin, 0x40000 bytes */
    const uint8_t *tgp_data = nullptr;         /* copro_data.bin, if the game has one, and its 32-bit words */
    uint32_t tgp_data_words = 0;
    const struct TgpNative *tgp_native = nullptr;   /* the TGP program translated to C++, if any (tgp_native.h) */
    /* called at every vblank before the frame counter moves (MAME screen_vblank); hosts that
     * draw use it to run the geometrizer on the display list */
    void (*on_vblank)(Model2Board &, void *) = nullptr;
    void *on_vblank_ctx = nullptr;
    /* a byte leaves for the sound board */
    void (*on_sound_byte)(Model2Board &, uint8_t, void *) = nullptr;
    void *on_sound_ctx = nullptr;
  };
  Wiring wiring;

  uint64_t now = 0;                    /* instructions executed at the last event */
  uint64_t time() const { return wiring.clock ? *wiring.clock : now; }
  uint64_t next_vblank = 0;
  uint64_t frames = 0;
  uint32_t intreq = 0, intena = 0;
  uint32_t timerval[4] = {}, timerorig[4] = {};
  uint64_t timerstart[4] = {}, timerend[4] = {};
  bool timerrun[4] = {};
  uint8_t io_port[8] = {}, io_config = 0xff, io_analog = 0;   /* all ports are inputs after reset */
  uint8_t gun_mux = 0;
  Eeprom93c46 eeprom;                  /* on port A (outputs) and bit 5 of port B (MAME eeprom_w, in0_r) */
  /* The original's I/O board (model1io, model1io2): the RAM it shares with the i960, a byte every
   * two addresses. Its Z80's program is not run: what it does with each command is done here */
  uint8_t io_ram[0x800] = {};
  /* Player inputs, set by the host (MAME INPUT_PORTS of a gun game). Buttons are active low. */
  enum : uint8_t { COIN1 = 0x01, COIN2 = 0x02, TEST = 0x04, SERVICE = 0x08, START1 = 0x10, START2 = 0x20 };
  enum : uint8_t { TRIGGER1 = 0x01, TRIGGER2 = 0x02 };
  uint8_t in0 = 0xff;                  /* port B: coins, test, service, start */
  uint8_t in1 = 0xff;                  /* port C: triggers */
  uint8_t in2 = 0xff, sw = 0xff;       /* port D, port G: board switches */
  uint8_t sw2 = 0xff, sw3 = 0xff;      /* the original's I/O board has three rows of switches */
  /* gun board values in MAME's order: P1_Y, P1_X, P2_Y, P2_X (power_on: the screen's centre) */
  uint16_t gun[4] = {511, 511, 511, 511};
  /* Aims a gun at a screen position, 0..1 from the top left; outside means off screen (reload).
   * aim_side: a wide picture's sides, in screen widths: x from -aim_side to 1 + aim_side is on
   * the screen too (the gun board's 10 bits go on beyond the 4:3 screen's values) */
  float aim_side = 0.f;
  bool offscreen[2] = {false, false};
  /* lightgun_offscreen_r, what the game reads for it: bit 0 / 1 player 1 / 2 off the screen. MAME
   * counts a 5 % border as off too, as a light gun that misses the picture; here the guns are
   * aimed where they point (aim()), so off the screen is only off it (with the border, a shot
   * near the edge of a 4:3 picture was a reload) */
  uint8_t offscreen_bits() const { return uint8_t(0xfc | (offscreen[0] ? 1 : 0) | (offscreen[1] ? 2 : 0)); }
  void aim(int player, float x, float y)
  {
    const bool off = !(x >= -aim_side && x <= 1 + aim_side && y >= 0 && y <= 1);   /* NaN: off too */
    offscreen[player] = off;
    const GunRange &r = wiring.gun_range[player];
    const float gx = float(r.x_min) + x * float(r.x_max - r.x_min) + 0.5f;
    gun[player * 2 + 1] = off ? uint16_t(r.x_min) : uint16_t(gx < 0.f ? 0.f : gx > 1023.f ? 1023.f : gx);   /* 10 bits */
    gun[player * 2] = off ? uint16_t(r.y_min) : uint16_t(r.y_min + y * (r.y_max - r.y_min) + 0.5f);
  }
  /* geometry: the TGP coprocessor and the geometrizer upload path (push_geo_data) */
  Model2Tgp tgp;
  uint32_t coproctl = 0, geoctl = 0, videocontrol = 0, geo_write_start = 0, geo_read_start = 0;
  uint64_t geo_writes = 0, geo_bad = 0;
  /* video registers kept for the renderer: System 24 tile chip sync offsets and the 3D Z clip */
  uint16_t xhout = 0, xvout = 0;
  uint32_t zclip = 0;
  uint32_t render_mode = 0;            /* bit 2: the 3D changes every frame (60 Hz), not every two */
  /* at a vblank: whether the geometry processor starts on a display list (MAME screen_vblank) */
  bool list_starts() const { return (videocontrol & 1) == 0 || (frames & 1) == 0; }

  /* i8251 UART to the sound board (MIDI, 31,250 baud). TxRDY raises interrupt 10, which is how
   * a game sends its queue of sound commands one byte at a time (MAME sound_ready_w). */
  static constexpr uint64_t UART_BYTE_INSNS = CPU_HZ / CYCLES_PER_INSN * 10 / 31250;
  uint8_t uart_command = 0;
  bool uart_mode_next = true;          /* the next control write is the mode byte */
  bool uart_tx_busy = false;
  uint64_t uart_tx_end = 0;
  uint64_t uart_sent = 0;
  bool uart_txrdy() const { return (uart_command & 1) && !uart_tx_busy; }
  void uart_ready_changed();
  uint64_t lines_changed = ~0ull;      /* time of a request raised outside advance() */
  void poll_lines();
  /* the parts of the board take the wiring: after power_on() and whenever the host changes it */
  void connect()
  {
    tgp.bufferram = wiring.bufferram; tgp.tables = wiring.tgp_tables; tgp.native = wiring.tgp_native; tgp.cpu.bus = &tgp;
    tgp.data_rom = wiring.tgp_data; tgp.data_rom_words = wiring.tgp_data_words;
  }
  /* everything as after switching on, the host's wiring kept (the EEPROM's contents too are the
   * board's, as the battery RAM is the bus's: the host keeps them across a reset, nvram.h) */
  void power_on();

  Model2Board();
  /* true when the address belongs to a device here; v gets the value read */
  bool read(uint32_t a, int bytes, uint32_t &v);
  bool write(uint32_t a, uint32_t v, int bytes);
  /* moves time to `insns` and fires what is due */
  void advance(uint64_t insns);
  uint64_t next_event() const;
  /* level of the four i960 IRQ lines (MAME model2_state::irq_update) */
  int line(int n) const;
  /* lines that went low since the last event (an ack): the hosts lower them first, so the next
   * request is a rising edge again, as with MAME's immediate irq_update() */
  int dropped = 0;
  void note_drops(uint32_t before);
  /* one line of geometry statistics, printed by both hosts */
  void report() const;

private:
  void push_geo_data(uint32_t v);
  uint8_t io_read(int reg);
  void io_write(int reg, uint8_t v);
  void io_board_write(uint32_t at, uint8_t v);
  void io_board_inputs();
};
