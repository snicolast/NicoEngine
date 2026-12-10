// Yamaha SCSP (YMF292): 32 PCM slots with envelopes, LFOs and FM, plus the
// effects DSP. Behaviour follows docs/sound_spec.md sections 3 and 4.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

// What a game does to some voices of its own (Scsp::set_voices): told of
// each key-on, it may take the slot, and then mixes that slot's direct
// output itself until the slot is keyed on again (an effect it makes louder
// or places elsewhere). Called from the sound board's thread.
struct ScspVoices {
    virtual ~ScspVoices() = default;
    // A slot of chip `chip` (0 master, 1 slave) keyed on, its sample at
    // `base` in the chip's RAM: true to mix it with mix()
    virtual bool key_on(int /*chip*/, int /*slot*/, const uint8_t* /*ram*/, uint32_t /*ram_mask*/, uint32_t /*base*/) {
        return false;
    }
    // A taken slot's sample, with its total level, direct pan and direct
    // send level (> 0): adds what it gives to the chip's left and right
    virtual void mix(int /*chip*/, int /*slot*/, int32_t /*sample*/, int /*tl*/, int /*dipan*/, int /*disdl*/,
                     int32_t& /*left*/, int32_t& /*right*/) {}
};

class Scsp {
public:
    void init(uint8_t* ram, uint32_t ram_size, bool master);

    // Register window access from the 68000 (offset = address & 0xFFFF)
    uint16_t read16(uint32_t off);
    uint8_t read8(uint32_t off);
    void write16(uint32_t off, uint16_t v);
    void write8(uint32_t off, uint8_t v);

    // One 44.1 kHz output sample (slots, DSP and effect returns), on the
    // 16-bit scale but without dropping the bits below it
    void render(float& left, float& right);
    void tick_timers();
    int irq_level();
    // Without the effects DSP (most of the cost), e.g. while the silent boot
    // screens are skipped at full speed
    void set_dsp_enabled(bool on) { dsp_on_ = on; }
    // Sample interpolation of both chips: linear as the hardware, or 4-point
    // cubic (smoother low-pitched samples, less high-frequency grit)
    static void set_cubic(bool on) { cubic_ = on; }
    // A game's own voices (ScspVoices), both chips; null: none
    static void set_voices(ScspVoices* voices) { voices_ = voices; }
    // The direct output of the slots played loud (direct send level 4 or
    // more) that also go to the effects, times this (4.12 fixed point: 4096
    // as the chip). A game whose big effects drowned under the rest raises them
    static void set_effect_boost(int q12) { effect_boost_ = q12; }
    // The looping voices fade out (over 0.3 s) while on and back when off;
    // the one-shot sounds still play. Both chips
    static void quiet_loops(bool on) { loops_quiet_ = on; }
    // The chip's own gain (1 = full) for total level `tl`, pan `pan` (0..31)
    // and send level `dl` (0..7) on the left or right
    static float level(int tl, int pan, int dl, bool right);
    // Key-ons on stopped slots that the Supermodel rule would have ignored (diagnostics)
    static uint32_t restarted() { return restarted_; }

    void midi_in(uint8_t b);
    bool midi_pending() const { return midi_r_ != midi_w_; }

    // Game states (sound_board.cpp): the registers, slots, timers, MIDI and
    // DSP, field by field (not this chip's RAM, its DSP switch or what init
    // set): state_size() bytes, which save_state appends to `out` and
    // load_state reads from p on, moving it past them
    static size_t state_size();
    void save_state(std::vector<uint8_t>& out) const;
    void load_state(const uint8_t*& p);
    // States saved before the sound had its own version kept each chip byte
    // for byte, as the class was laid out then (64-bit build)
    static size_t legacy_size();
    void load_legacy(const uint8_t* p);

private:
    enum EgState { ATTACK, DECAY1, DECAY2, RELEASE };
    struct Slot {
        bool active = false, back = false;
        int32_t cur = 0, nxt = 0;
        uint32_t base = 0, step = 0;
        int32_t level = 0;   // EG level, 10.16 fixed point
        EgState state = RELEASE;
        uint32_t ar = 0, d1r = 0, d2r = 0, rr = 0;
        int dl_thr = 0;
        bool eg_hold = false;
        uint16_t plfo_phase = 0, alfo_phase = 0, plfo_step = 0, alfo_step = 0;
    };

    uint16_t& sreg(int slot, int word) { return slot_regs_[slot][word]; }
    void key_on_off();
    void start_slot(int s);
    void stop_slot(int s);
    void update_slot_rates(int s, bool all);
    void update_pitch(int s);
    void update_lfo(int s);
    int32_t slot_sample(int s);
    int32_t eg_update(int s);
    int plfo(int s);
    int alfo(int s);
    uint16_t ram16(uint32_t byte_addr) const;
    void dsp_step();
    void write_common(int word, uint16_t v);
    template <class F>
    void state_fields(F& f);

    static inline bool cubic_ = false;   // a setting, not part of game states
    static inline uint32_t restarted_ = 0;
    // Settings, not part of game states
    static inline ScspVoices* voices_ = nullptr;
    static inline int effect_boost_ = 4096;
    static inline bool loops_quiet_ = false;
    static inline float loops_gain_ = 1.0f;
    bool taken_[32] = {};   // slots ScspVoices mixes (not part of game states)

    uint8_t* ram_ = nullptr;
    uint32_t ram_mask_ = 0;
    bool master_ = false;

    uint16_t slot_regs_[32][16] = {};
    uint16_t common_[0x18] = {};
    Slot slots_[32];
    int16_t stack_[64] = {};
    int stack_ptr_ = 0;
    bool dsp_on_ = true;

    // Timers (8.8 counters, 0xFFFF = expired) and MIDI
    uint32_t timer_[3] = {0xFFFF, 0xFFFF, 0xFFFF};
    uint8_t midi_fifo_[256] = {};
    uint8_t midi_r_ = 0, midi_w_ = 0;
    uint32_t midi_dropped_ = 0;   // bytes lost to a full FIFO (diagnostics)
    int monitor_slot_ = 0;

    // DSP
    int16_t coef_[64] = {};
    uint16_t madrs_[32] = {};
    uint16_t mpro_[128 * 4] = {};
    int32_t temp_[128] = {}, mems_[32] = {}, mixs_[16] = {};
    int16_t efreg_[16] = {};
    uint32_t dec_ = 0;
    bool dsp_running_ = false;
};
