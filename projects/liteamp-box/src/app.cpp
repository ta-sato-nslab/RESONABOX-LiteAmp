// LiteAmp for RESONA BOX (org.nslab.liteamp-box)
// Developer: n-s-lab.tokyo
//
// Architecture:
//   Guitar -> [CH A: liteamp-pre -> Factory NAM] \
//                                                 +-> [Shared Factory Cab (or OFF)] -> [Shared liteamp-post] -> Out
//   Guitar -> [CH B: liteamp-pre -> Factory NAM] /
//
// Controls (Main View):
//   Enc1 (KNOB)      turn: move focus (AMP -> CAB -> GATE -> INPUT -> OUTPUT -> COLOR -> DELAY)
//                    click: toggle AMP/CAB ON/OFF or reset focused knob to default
//                    double-click: save both channels & settings to persistent app storage
//                    long-press: toggle Key Lock ON/OFF (blocks Enc1 & Enc2 turn)
//   Enc2 (FSW)       turn: adjust focused parameter / model immediately
//                    click: fade between CH A and CH B
//                    long-press: open Config (operated with Enc1)
#include <stdint.h>
#include <resona/platform.h>
#include <resona/ui.h>
#include <resona/font.h>
#include <resona/rgb.h>
#include <resona/math.h>
#include <resona/libc.h>
#include <resona/effects.hpp>

#include "font_chakra13.h"
#include "font_chakra10.h"

namespace {

static const resona_platform *P = nullptr;
static resona::Effects g_fx;

static constexpr uint32_t kMaxModelSlots = 30u;
static constexpr uint32_t kModelOff = 30u;
static constexpr uint32_t kNumPresets = 16u;
static constexpr uint32_t kPresetNameLen = 12u;
static constexpr uint32_t kStoreMagic = 0x4C413330u;      // 'LA30'
static constexpr uint32_t kPresetBankMagic = 0x4C415033u; // 'LAP3'
static constexpr uint32_t kPresetBankOffset = 256u;
static constexpr uint32_t kChBannerMs = 1000u;
static constexpr uint32_t kTimerPoll = 1u;
static constexpr uint32_t kTimerChannelSwitch = 2u;
// Pre ramps over 12 ms. Allow one 256-frame block for parameter delivery before rerouting.
static constexpr uint32_t kChannelSwitchHoldMs = 20u;
static constexpr uint32_t kPreActiveParam = 3u;
static constexpr uint8_t kDefaultAmpSlot = 28u;
static constexpr uint8_t kDefaultCabSlot = 28u;
static constexpr uint8_t kAccentCount = 5u;

enum AccentColorId : uint8_t {
    ACCENT_AUTO = 0u,
    ACCENT_RED = 1u,
    ACCENT_BLUE = 2u,
    ACCENT_GREEN = 3u,
    ACCENT_YELLOW = 4u,
    ACCENT_PURPLE = 5u,
    ACCENT_CHOICE_COUNT = 6u
};

struct AccentColorInfo {
    const char *name;
    uint8_t r, g, b;
};

// 5-color accent palette (Red, Blue, Green, Yellow, Purple)
static constexpr AccentColorInfo kAccentPalette[kAccentCount] = {
    {"RED",    0xFF, 0x40, 0x55},
    {"BLUE",   0x3F, 0x9C, 0xFF},
    {"GREEN",  0x28, 0xE0, 0x8C},
    {"YELLOW", 0xFF, 0xDC, 0x3A},
    {"PURPLE", 0xB8, 0x6B, 0xFF},
};

// Deterministic pseudo-random initial colors per slot 0..29 (evenly distributed, no adjacent repeats)
static constexpr uint8_t kDefaultSlotColors[kMaxModelSlots] = {
    0u, 2u, 4u, 1u, 3u,
    4u, 1u, 0u, 3u, 2u,
    1u, 3u, 2u, 4u, 0u,
    3u, 0u, 4u, 2u, 1u,
    2u, 4u, 1u, 0u, 3u,
    1u, 3u, 0u, 2u, 4u,
};

enum FocusItem : uint8_t {
    FOC_AMP = 0,
    FOC_CAB,
    FOC_GATE,
    FOC_INPUT,
    FOC_OUTPUT,
    FOC_COLOR,
    FOC_DELAY,
    FOC_COUNT
};

enum class ChannelSwitch : uint8_t { Idle, NamOverlap, FadeOut };

enum MenuRow : uint8_t {
    MENU_PRESETS = 0,
    MENU_LATENCY,
    MENU_AUDIO,
    MENU_COPY_CH,
    MENU_EQ_ENABLE,
    MENU_EQ_EDIT,
    MENU_GAIN_MATCH,
    MENU_MIDI_THRU,
    MENU_CH_A_COLOR,
    MENU_CH_B_COLOR,
    MENU_SAVE,
    MENU_BACK,
    MENU_COUNT
};

enum class ConfigPage : uint8_t { Menu, Presets, Eq, Match };
enum class MatchPhase : uint8_t { Ready, WaitA, SampleA, WaitB, SampleB, Done, Failed };
enum class MatchCommand : uint8_t { Cancel = 0, StartA = 1, StartB = 2, ApplyBtoA = 3, Clear = 4, Pause = 5, ApplyAtoB = 6 };

static constexpr uint32_t kConfigMagic = 0x4C414331u;
static constexpr uint32_t kPostEqEnable = 5u;
static constexpr uint32_t kPostEqFirst = 6u;
static constexpr uint32_t kPostMatchChannel = 16u;
static constexpr uint32_t kPostMatchCommand = 17u;
static constexpr uint32_t kMatchSettleMs = 500u;
static constexpr uint32_t kMatchListenMs = 3200u;

struct EqField {
    int16_t min, max, def;
    enum Unit : uint8_t { Hz, Db, Q } unit;
};
static constexpr EqField kEqFields[] = {
    {20, 500, 120, EqField::Hz},
    {-24, 24, 0, EqField::Db},
    {1000, 16000, 4000, EqField::Hz},
    {-24, 24, 0, EqField::Db},
    {40, 12000, 350, EqField::Hz},
    {-24, 24, 0, EqField::Db},
    {3, 80, 10, EqField::Q},
    {40, 12000, 1800, EqField::Hz},
    {-24, 24, 0, EqField::Db},
    {3, 80, 10, EqField::Q},
};
static constexpr uint8_t kEqFieldCount = sizeof(kEqFields) / sizeof(kEqFields[0]);

struct EqBand {
    const char *tab;
    uint8_t first_field, fields;
};
static constexpr EqBand kEqBands[] = {
    {"LOW", 0u, 2u}, {"MID 1", 4u, 3u}, {"MID 2", 7u, 3u}, {"HIGH", 2u, 2u},
};
static constexpr uint8_t kEqBandCount = sizeof(kEqBands) / sizeof(kEqBands[0]);

struct EqSelection { uint8_t band, dial; };

static EqSelection eq_selection(uint8_t cursor)
{
    for (uint8_t band = 0; band < kEqBandCount; ++band) {
        if (cursor < kEqBands[band].fields) return {band, cursor};
        cursor -= kEqBands[band].fields;
    }
    return {0u, 0u};
}

struct ChannelParams {
    uint8_t amp;          // 0..29 (device NAM slot)
    uint8_t amp_enabled;  // 0 = OFF (NAM bypassed), 1 = ON
    int16_t gate_tenths;  // 0..800 (0 = OFF, 10..800 => 1.0..80.0 dB amount)
    int16_t input_tenths; // -240..+120 (-24.0..+12.0 dB in 0.1 dB steps)
    uint16_t out_permille;// 0..1000 normalized OutputTaper position (800 = 0.0 dB)
    int8_t color_pct;     // -100..+100 %
    uint8_t delay_pct;    // 0..100 %
};

struct ConfigSettings {
    uint32_t magic;
    int16_t eq[kEqFieldCount];
    uint8_t eq_enabled;
    uint8_t bypass;
};

struct PersistentStore {
    uint32_t magic;
    ChannelParams ch[2];
    uint8_t cab_slot;                    // 0..29 (device IR slot)
    uint8_t cab_enabled;                 // 0 = OFF, 1 = ON
    uint8_t active_ch;                   // 0 or 1
    uint8_t midi_thru;                   // 0 = OFF, 1 = ON (for non-SysEx MIDI messages)
    uint8_t ch_color[2];                 // 0 = AUTO, 1..5 = RED/BLUE/GREEN/YELLOW/PURPLE
    uint8_t nam_color[kMaxModelSlots];   // 0..4 default accent color per NAM slot
    uint8_t reserved[2];
    ConfigSettings config;
};
static_assert(sizeof(PersistentStore) <= kPresetBankOffset, "PersistentStore exceeds kPresetBankOffset");

struct TonePreset {
    uint8_t valid;             // 0 = empty, 1 = populated
    uint8_t cab_slot;          // 0..29 (device IR slot)
    uint8_t cab_enabled;       // 0 = OFF, 1 = ON
    uint8_t active_ch;         // 0 or 1
    char name[kPresetNameLen]; // fixed 12-byte ASCII name, zero-padded
    ChannelParams ch[2];       // 2ch params only
};
struct PresetBank {
    uint32_t magic;
    uint8_t active_preset;     // 0..15
    uint8_t reserved[3];
    TonePreset slots[kNumPresets];
};
static_assert(kPresetBankOffset + sizeof(PresetBank) <= 4096u, "PresetBank exceeds app_store");

struct AppState {
    PersistentStore store;
    PresetBank presets;

    // Discovered device NAM & IR slots (0..29)
    char nam_names[kMaxModelSlots][20];
    bool nam_used[kMaxModelSlots];
    uint8_t nam_avail[kMaxModelSlots];
    uint8_t nam_avail_count;
    char ir_names[kMaxModelSlots][20];
    bool ir_used[kMaxModelSlots];
    uint8_t ir_avail[kMaxModelSlots];
    uint8_t ir_avail_count;
    bool has_pre_pack;
    bool has_post_pack;

    // The inactive NAM can stay resident without being connected to the playing graph.
    bool graph_begun;
    bool graph_ready;
    bool shared_pre;      // The committed graph uses Pre A for both channels.
    bool config_post;
    int last_graph_err;
    resona_effect_handle h_pre[2];
    resona_effect_handle h_nam;
    resona_effect_handle h_standby_nam;
    resona_effect_handle h_fader[2];
    resona_effect_handle h_cab;
    resona_effect_handle h_post;
    uint8_t loaded_amp;
    uint8_t standby_amp;
    uint8_t refused_standby_amp;
    uint8_t loaded_cab;

    // UI & performance state
    uint8_t focus;        // FocusItem
    bool key_locked;
    bool in_menu;
    uint8_t menu_row;
    ConfigPage config_page;
    uint8_t preset_cursor;
    uint8_t eq_row;
    MatchPhase match_phase;
    uint8_t match_return_ch;
    uint8_t match_row;       // 0: MATCH B TO A, 1: MATCH A TO B, 2: CLEAR
    uint8_t match_target_ch; // 1: A基準でB調整, 0: B基準でA調整
    uint32_t match_started;
    uint32_t match_signal_ms;
    uint32_t match_out_sum[2];
    uint32_t match_out_cnt[2];
    bool match_trim_active;
    bool match_rec_valid;
    uint8_t match_rec_ch;
    uint16_t match_rec_permille;
    int16_t match_rec_delta_half;
    bool match_result_view;
    uint32_t enc2_last_turn_ms;
    int8_t enc2_last_dir;
    uint8_t enc2_focus_tag;
    uint8_t enc2_streak;
    bool muted;
    int32_t block_frames; // 64, 128, 256
    int32_t midi_channel; // 0 = OMNI, 1..16
    uint8_t midi_sync_ports; // bitmask of RESONA_MIDI_* subscribed via SysEx/CC102
    bool midi_state_dirty;
    bool midi_presets_dirty;
    bool midi_meter_dirty;
    uint32_t last_midi_push_ms;
    uint32_t last_meter_push_ms;
    uint32_t midi_tx_exclude_port;
    bool switch_suppress_cc;
    ChannelSwitch channel_switch;
    uint8_t pending_ch;
    uint32_t switch_due;
    bool switch_timer_started;

    // Meters & status
    uint8_t in_level;     // 0..9
    uint8_t out_level;    // 0..9
    uint8_t cpu_pct;      // 0..100+
    uint32_t clip_until_ms;
    uint32_t ch_banner_until_ms;
    uint32_t toast_until_ms;
    bool toast_warn;
    char toast[28];

    bool font13_ok;
    bool font10_ok;
    bool dirty;
    uint32_t now_ms;
    bool fallback_triggered;
};

static inline int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static inline uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b)
{
    return RESONA_RGB(r, g, b);
}

static inline uint16_t dim_rgb(uint8_t r, uint8_t g, uint8_t b, uint32_t pct)
{
    return RESONA_RGB((r * pct) / 100u, (g * pct) / 100u, (b * pct) / 100u);
}

static bool streq_ci(const char *a, const char *b)
{
    if (!a || !b) return false;
    while (*a && *b) {
        char ca = *a++;
        char cb = *b++;
        if (ca >= 'a' && ca <= 'z') ca = (char)(ca - 'a' + 'A');
        if (cb >= 'a' && cb <= 'z') cb = (char)(cb - 'a' + 'A');
        if (ca != cb) return false;
    }
    return *a == '\0' && *b == '\0';
}

static bool str_contains_ci(const char *hay, const char *needle)
{
    if (!hay || !needle || !*needle) return false;
    for (const char *h = hay; *h; ++h) {
        const char *a = h;
        const char *b = needle;
        while (*a && *b) {
            char ca = *a;
            char cb = *b;
            if (ca >= 'a' && ca <= 'z') ca = (char)(ca - 'a' + 'A');
            if (cb >= 'a' && cb <= 'z') cb = (char)(cb - 'a' + 'A');
            if (ca != cb) break;
            ++a;
            ++b;
        }
        if (*b == '\0') return true;
    }
    return false;
}

static void copy_label(char *dst, size_t cap, const char *src)
{
    if (!dst || cap == 0u) return;
    size_t i = 0u;
    if (src) {
        while (src[i] && i + 1u < cap) {
            dst[i] = src[i];
            ++i;
        }
    }
    dst[i] = '\0';
}

// Exact LiteAmp OutputTaper: maps normalized [0..1000] (0..100.0%) -> [-96..+24] dB
static float output_permille_to_db(uint16_t permille)
{
    if (permille == 0u) return -96.0f;
    if (permille >= 1000u) return 24.0f;
    const float x = (float)permille * 0.001f;
    if (x <= 0.20f) {
        // Linear amplitude from -inf (-96) to -24 dB
        const float amp24 = resona_db_to_lin(-24.0f);
        const float amp = amp24 * (x / 0.20f);
        if (amp <= 1.6e-5f) return -96.0f;
        const float db = 6.0205999f * resona_log2f(amp);
        return db < -96.0f ? -96.0f : db;
    }
    if (x <= 0.80f) {
        return -24.0f + (x - 0.20f) * 40.0f;  // 0.80 -> 0.0 dB
    }
    return (x - 0.80f) * 120.0f;              // 1.00 -> +24.0 dB
}

// Reverse OutputTaper: maps [-96..+24] dB back to normalized [0..1000]
static uint16_t db_to_output_permille(float db)
{
    if (!(db == db) || db <= -95.5f) return 0u;
    if (db >= 24.0f) return 1000u;
    float x;
    if (db < -24.0f) {
        const float amp = resona_db_to_lin(db);
        const float amp24 = resona_db_to_lin(-24.0f);
        x = 0.20f * (amp / amp24);
    } else if (db <= 0.0f) {
        x = 0.20f + (db + 24.0f) / 40.0f;
    } else {
        x = 0.80f + db / 120.0f;
    }
    const int pm = (int)(x * 1000.0f + 0.5f);
    return (uint16_t)clampi(pm, 0, 1000);
}

static void format_output_db(char *dst, size_t cap, uint16_t permille, bool with_unit)
{
    if (!dst || cap == 0u) return;
    const float out_db = output_permille_to_db(permille);
    if (permille == 0u || out_db <= -95.0f) {
        snprintf(dst, cap, "-INF");
        return;
    }
    const int out_t = (int)(out_db >= 0.0f ? (out_db * 10.0f + 0.5f) : (out_db * 10.0f - 0.5f));
    const int out_a = out_t < 0 ? -out_t : out_t;
    snprintf(dst, cap, "%s%d.%d%s",
             out_t < 0 ? "-" : (out_t > 0 ? "+" : ""),
             out_a / 10, out_a % 10,
             with_unit ? " dB" : "");
}

static void set_toast(AppState *s, const char *msg, uint32_t dur_ms = 1200u, bool warn_style = false)
{
    uint32_t i = 0u;
    while (msg && msg[i] && i < sizeof(s->toast) - 1u) {
        s->toast[i] = msg[i];
        ++i;
    }
    s->toast[i] = '\0';
    s->toast_until_ms = s->now_ms + dur_ms;
    s->toast_warn = warn_style;
    s->dirty = true;
}

static void set_defaults(PersistentStore &st)
{
    st.magic = kStoreMagic;
    // CH A default: slot 28 clean/crunch (same-head 2ch ready for low-lag switch)
    st.ch[0].amp = kDefaultAmpSlot;
    st.ch[0].amp_enabled = 1u;
    st.ch[0].gate_tenths = 0;      // OFF
    st.ch[0].input_tenths = -80;   // -8.0 dB (edge-of-breakup crunch)
    st.ch[0].out_permille = 830u;  // +3.6 dB level compensation for clean/crunch
    st.ch[0].color_pct = 0;
    st.ch[0].delay_pct = 15u;

    // CH B default: same slot high-gain lead
    st.ch[1].amp = kDefaultAmpSlot;
    st.ch[1].amp_enabled = 1u;
    st.ch[1].gate_tenths = 220;    // -58.0 dB threshold
    st.ch[1].input_tenths = 60;    // +6.0 dB (saturated lead)
    st.ch[1].out_permille = 800u;  // 0.0 dB
    st.ch[1].color_pct = 25;
    st.ch[1].delay_pct = 35u;

    st.cab_slot = kDefaultCabSlot;
    st.cab_enabled = 1u;
    st.active_ch = 0u;          // Start on CH A
    st.midi_thru = 0u;
    st.ch_color[0] = ACCENT_AUTO;
    st.ch_color[1] = ACCENT_AUTO;
    for (uint32_t i = 0u; i < kMaxModelSlots; ++i) {
        st.nam_color[i] = kDefaultSlotColors[i];
    }
    st.reserved[0] = 0u;
    st.reserved[1] = 0u;
}

static void sanitize_channel_params(ChannelParams &cp)
{
    if (cp.amp >= kMaxModelSlots) cp.amp = kDefaultAmpSlot;
    cp.amp_enabled = cp.amp_enabled ? 1u : 0u;
    cp.gate_tenths = (int16_t)clampi(cp.gate_tenths, 0, 800);
    cp.input_tenths = (int16_t)clampi(cp.input_tenths, -240, 120);
    if (cp.out_permille > 1000u) cp.out_permille = 800u;
    cp.color_pct = (int8_t)clampi(cp.color_pct, -100, 100);
    if (cp.delay_pct > 100u) cp.delay_pct = 0u;
}

static void default_preset_name(char *dst, uint8_t idx)
{
    char tmp[16];
    const unsigned n = (unsigned)(idx % kNumPresets) + 1u;
    snprintf(tmp, sizeof(tmp), "PRESET %02u", n);
    for (uint32_t i = 0u; i < kPresetNameLen; ++i) dst[i] = '\0';
    for (uint32_t i = 0u; i < kPresetNameLen && tmp[i]; ++i) dst[i] = tmp[i];
}

static void sanitize_preset_name(char *dst, const char *src, size_t src_len, uint8_t fallback_idx)
{
    char buf[kPresetNameLen];
    size_t len = 0u;
    for (size_t i = 0u; i < src_len && len < kPresetNameLen; ++i) {
        const char ch = src[i];
        if (ch == '\0') break;
        if (ch >= 0x20 && ch <= 0x7E) buf[len++] = ch;
    }
    while (len > 0u && buf[len - 1u] == ' ') --len;
    if (len == 0u) {
        default_preset_name(dst, fallback_idx);
        return;
    }
    for (uint32_t i = 0u; i < kPresetNameLen; ++i) {
        dst[i] = (i < len) ? buf[i] : '\0';
    }
}

static void preset_name_cstr(const TonePreset &p, char *out, size_t cap)
{
    if (!out || cap == 0u) return;
    size_t i = 0u;
    while (i < kPresetNameLen && i + 1u < cap && p.name[i]) {
        out[i] = p.name[i];
        ++i;
    }
    out[i] = '\0';
}

static void validate_store(PersistentStore &st)
{
    if (st.magic != kStoreMagic) {
        set_defaults(st);
        st.config.magic = 0u;
    }
    for (int c = 0; c < 2; ++c) {
        sanitize_channel_params(st.ch[c]);
        if (st.ch_color[c] >= ACCENT_CHOICE_COUNT) st.ch_color[c] = ACCENT_AUTO;
    }
    if (st.cab_slot >= kMaxModelSlots) st.cab_slot = kDefaultCabSlot;
    st.cab_enabled = st.cab_enabled ? 1u : 0u;
    st.active_ch &= 1u;
    st.midi_thru = st.midi_thru ? 1u : 0u;
    for (uint32_t i = 0u; i < kMaxModelSlots; ++i) {
        if (st.nam_color[i] >= kAccentCount) st.nam_color[i] = kDefaultSlotColors[i];
    }
    if (st.config.magic != kConfigMagic) {
        st.config = {};
        st.config.magic = kConfigMagic;
        for (uint8_t i = 0; i < kEqFieldCount; ++i) st.config.eq[i] = kEqFields[i].def;
    }
    for (uint8_t i = 0; i < kEqFieldCount; ++i) {
        st.config.eq[i] = (int16_t)clampi(st.config.eq[i], kEqFields[i].min, kEqFields[i].max);
    }
    st.config.eq_enabled = !!st.config.eq_enabled;
    st.config.bypass = !!st.config.bypass;
}

static void validate_presets(PresetBank &pb, const PersistentStore &fallback_store)
{
    if (pb.magic != kPresetBankMagic) {
        pb = {};
        pb.magic = kPresetBankMagic;
        pb.active_preset = 0u;
        // Initialize slot 0 from current 2ch tone so bank starts with a usable tone
        TonePreset &p0 = pb.slots[0];
        p0.valid = 1u;
        p0.cab_slot = fallback_store.cab_slot < kMaxModelSlots ? fallback_store.cab_slot : kDefaultCabSlot;
        p0.cab_enabled = fallback_store.cab_enabled ? 1u : 0u;
        p0.active_ch = fallback_store.active_ch & 1u;
        p0.ch[0] = fallback_store.ch[0];
        p0.ch[1] = fallback_store.ch[1];
        sanitize_preset_name(p0.name, "INIT", 4u, 0u);
        for (uint32_t i = 1u; i < kNumPresets; ++i) {
            pb.slots[i].cab_slot = p0.cab_slot;
            pb.slots[i].cab_enabled = 1u;
            pb.slots[i].ch[0].amp = kDefaultAmpSlot;
            pb.slots[i].ch[0].amp_enabled = 1u;
            pb.slots[i].ch[1].amp = kDefaultAmpSlot;
            pb.slots[i].ch[1].amp_enabled = 1u;
            default_preset_name(pb.slots[i].name, (uint8_t)i);
        }
    }
    if (pb.active_preset >= kNumPresets) pb.active_preset = 0u;
    for (uint32_t i = 0u; i < kNumPresets; ++i) {
        TonePreset &tp = pb.slots[i];
        tp.valid = tp.valid ? 1u : 0u;
        if (tp.cab_slot >= kMaxModelSlots) tp.cab_slot = kDefaultCabSlot;
        tp.cab_enabled = tp.cab_enabled ? 1u : 0u;
        tp.active_ch &= 1u;
        sanitize_channel_params(tp.ch[0]);
        sanitize_channel_params(tp.ch[1]);
        sanitize_preset_name(tp.name, tp.name, kPresetNameLen, (uint8_t)i);
    }
}

static void save_preset_bank(AppState *s)
{
    if (P && P->app_store_write) {
        P->app_store_write(kPresetBankOffset, &s->presets, sizeof(s->presets));
    }
}

static void save_store(AppState *s)
{
    if (P && P->app_store_write) {
        P->app_store_write(0u, &s->store, sizeof(s->store));
    }
}

static inline uint8_t effective_amp_id(const ChannelParams &cp)
{
    return cp.amp_enabled ? (cp.amp < kMaxModelSlots ? cp.amp : kDefaultAmpSlot) : (uint8_t)kModelOff;
}

static bool is_same_amp_model(const AppState *s)
{
    return effective_amp_id(s->store.ch[0]) == effective_amp_id(s->store.ch[1]);
}

static bool is_same_amp_ch_b(const AppState *s)
{
    return (s->store.active_ch & 1u) == 1u &&
           s->store.ch_color[1] == ACCENT_AUTO &&
           is_same_amp_model(s);
}

static AccentColorInfo resolve_channel_color_info(const AppState *s, uint8_t ch)
{
    ch &= 1u;
    const uint8_t explicit_col = s->store.ch_color[ch];
    if (explicit_col >= ACCENT_RED && explicit_col < ACCENT_CHOICE_COUNT) {
        return kAccentPalette[explicit_col - 1u];
    }
    if (ch == 1u && is_same_amp_model(s)) {
        return {"WHITE", 0xFFu, 0xFFu, 0xFFu};
    }
    const uint8_t slot = s->store.ch[ch].amp < kMaxModelSlots ? s->store.ch[ch].amp : kDefaultAmpSlot;
    const uint8_t ci = s->store.nam_color[slot] % kAccentCount;
    return kAccentPalette[ci];
}

static void format_amp_label(const AppState *s, uint8_t slot, char *out, size_t cap)
{
    if (!out || cap == 0u) return;
    if (slot < kMaxModelSlots && s->nam_used[slot] && s->nam_names[slot][0]) {
        copy_label(out, cap, s->nam_names[slot]);
        return;
    }
    snprintf(out, cap, "NAM %02u", (unsigned)((slot < kMaxModelSlots ? slot : 0u) + 1u));
}

static void format_cab_label(const AppState *s, uint8_t slot, char *out, size_t cap)
{
    if (!out || cap == 0u) return;
    if (slot < kMaxModelSlots && s->ir_used[slot] && s->ir_names[slot][0]) {
        copy_label(out, cap, s->ir_names[slot]);
        return;
    }
    snprintf(out, cap, "IR %02u", (unsigned)((slot < kMaxModelSlots ? slot : 0u) + 1u));
}

static void trigger_channel_banner(AppState *s)
{
    s->ch_banner_until_ms = s->now_ms + kChBannerMs;
    s->dirty = true;
}

static void update_physical_led(AppState *s)
{
    if (!P || !P->rgb_set) return;
    const AccentColorInfo col = resolve_channel_color_info(s, s->store.active_ch);
    if (s->muted) {
        resona_rgb_config cfg = {
            RESONA_RGB_VERSION, sizeof(resona_rgb_config),
            RESONA_RGB_BREATHE, 1400u,
            col.r, col.g, col.b, 180u,
            0u, 0u, 0u, 0u
        };
        P->rgb_set(&cfg);
    } else {
        resona_rgb_config cfg = resona_rgb_solid(col.r, col.g, col.b, 210u);
        P->rgb_set(&cfg);
    }
}

static void scan_assets(AppState *s)
{
    for (uint32_t i = 0u; i < kMaxModelSlots; ++i) {
        s->nam_used[i] = false;
        s->nam_names[i][0] = '\0';
        s->nam_avail[i] = 0u;
        s->ir_used[i] = false;
        s->ir_names[i][0] = '\0';
        s->ir_avail[i] = 0u;
    }
    s->nam_avail_count = 0u;
    s->ir_avail_count = 0u;
    s->has_pre_pack = false;
    s->has_post_pack = false;

    if (!P || !P->entry_count || !P->entry_info) return;
    const int n = P->entry_count();
    uint8_t sonic_slot = 0xFFu;
    uint8_t straight_slot = 0xFFu;

    for (int i = 0; i < n; ++i) {
        resona_entry_info en;
        memset(&en, 0, sizeof(en));
        if (P->entry_info((uint32_t)i, &en) != RESONA_OK) continue;

        if (en.kind == RESONA_ENTRY_NAM) {
            const uint32_t idx = RESONA_ENTRY_INDEX(en.id);
            if (idx < kMaxModelSlots) {
                s->nam_used[idx] = true;
                copy_label(s->nam_names[idx], sizeof(s->nam_names[idx]), en.name);
                if (sonic_slot == 0xFFu && streq_ci(en.name, "SonicDrive")) {
                    sonic_slot = (uint8_t)idx;
                }
            }
        } else if (en.kind == RESONA_ENTRY_IR) {
            const uint32_t idx = RESONA_ENTRY_INDEX(en.id);
            if (idx < kMaxModelSlots) {
                s->ir_used[idx] = true;
                copy_label(s->ir_names[idx], sizeof(s->ir_names[idx]), en.name);
                if (straight_slot == 0xFFu && streq_ci(en.name, "Straight")) {
                    straight_slot = (uint8_t)idx;
                }
            }
        } else if (en.kind == RESONA_ENTRY_PACK) {
            if (streq_ci(en.name, "LiteAmp Pre")) s->has_pre_pack = true;
            if (streq_ci(en.name, "LiteAmp Post")) s->has_post_pack = true;
        }
    }

    for (uint32_t idx = 0u; idx < kMaxModelSlots; ++idx) {
        if (s->nam_used[idx]) s->nam_avail[s->nam_avail_count++] = (uint8_t)idx;
        if (s->ir_used[idx]) s->ir_avail[s->ir_avail_count++] = (uint8_t)idx;
    }

    if (s->nam_avail_count > 0u) {
        const uint8_t fallback_nam = sonic_slot != 0xFFu ? sonic_slot : s->nam_avail[0];
        for (uint8_t c = 0u; c < 2u; ++c) {
            if (s->store.ch[c].amp >= kMaxModelSlots || !s->nam_used[s->store.ch[c].amp]) {
                s->store.ch[c].amp = fallback_nam;
            }
        }
    }
    if (s->ir_avail_count > 0u) {
        const uint8_t fallback_ir = straight_slot != 0xFFu ? straight_slot : s->ir_avail[0];
        if (s->store.cab_slot >= kMaxModelSlots || !s->ir_used[s->store.cab_slot]) {
            s->store.cab_slot = fallback_ir;
        }
    }
}

static void push_pre_active(AppState *s, uint8_t ch)
{
    const bool active = s->store.active_ch == ch && s->channel_switch != ChannelSwitch::FadeOut;
    const bool has_fader = s->h_fader[0] && s->h_fader[1];
    if (s->h_pre[ch]) g_fx.param(s->h_pre[ch], kPreActiveParam, (has_fader || active) ? 1.0f : 0.0f);
    if (has_fader) g_fx.param(s->h_fader[ch], kPreActiveParam, active ? 1.0f : 0.0f);
}

static void set_pre_channel(const AppState *s, resona_effect_handle pre, const ChannelParams &cp)
{
    if (!pre) return;
    g_fx.param(pre, 0u, (float)cp.gate_tenths * 0.1f);
    g_fx.param(pre, 1u, (float)cp.input_tenths * 0.1f);
    const char *name = (s && cp.amp_enabled && cp.amp < kMaxModelSlots && s->nam_used[cp.amp]) ? s->nam_names[cp.amp] : "";
    const bool is_bass = cp.amp_enabled && str_contains_ci(name, "bass");
    g_fx.param(pre, 2u, is_bass ? 1.0f : 0.0f);
}

static void push_pre_params(AppState *s, uint8_t ch)
{
    set_pre_channel(s, s->h_pre[s->shared_pre ? 0u : ch], s->store.ch[ch]);
}

static void push_post_channel_params(AppState *s)
{
    if (!s->h_post) return;
    const ChannelParams &cp = s->store.ch[s->store.active_ch & 1u];
    if (s->config_post) g_fx.param(s->h_post, kPostMatchChannel, (float)s->store.active_ch);
    g_fx.param(s->h_post, 0u, (float)cp.color_pct);
    g_fx.param(s->h_post, 1u, (float)cp.delay_pct);
    g_fx.param(s->h_post, 2u, output_permille_to_db(cp.out_permille));
}

static bool matching(const AppState *s);
static int send_match(AppState *s, MatchCommand command);

static bool config_bypass(const AppState *s)
{
    return s->in_menu && !matching(s) && s->store.config.bypass && !s->muted;
}

static void push_post_mute(AppState *s)
{
    if (s->h_post) g_fx.param(s->h_post, 4u, (s->muted || (s->in_menu && !matching(s))) ? 1.0f : 0.0f);
}

static int push_eq_field(AppState *s, uint8_t row, int value)
{
    const EqField::Unit unit = kEqFields[row].unit;
    const float scale = unit == EqField::Hz ? 1.0f : (unit == EqField::Db ? 0.5f : 0.1f);
    return g_fx.param(s->h_post, kPostEqFirst + row, (float)value * scale);
}

static constexpr uint32_t kMidiPortNone = 0xFFFFFFFFu;
static constexpr uint32_t kMidiSuppressCc = 0xFFFFFFFEu;
static constexpr uint32_t kMidiPorts[3] = {RESONA_MIDI_USB, RESONA_MIDI_BLE, RESONA_MIDI_UART};

struct ScopedMidiExclude {
    AppState *s;
    uint32_t prev;
    ScopedMidiExclude(AppState *st, uint32_t ex) : s(st), prev(st->midi_tx_exclude_port) {
        st->midi_tx_exclude_port = ex;
    }
    ~ScopedMidiExclude() { s->midi_tx_exclude_port = prev; }
};

static uint8_t midi_tx_channel(const AppState *s)
{
    return (s->midi_channel >= 1 && s->midi_channel <= 16) ? (uint8_t)(s->midi_channel - 1) : 0u;
}

static void send_midi_cc(AppState *s, uint8_t cc, uint8_t val, uint32_t exclude_port = kMidiPortNone)
{
    if (!P || !P->midi_send) return;
    const uint32_t ex = (exclude_port != kMidiPortNone) ? exclude_port : s->midi_tx_exclude_port;
    if (ex == kMidiSuppressCc) return;
    const uint8_t msg[3] = {
        (uint8_t)(0xB0u | midi_tx_channel(s)),
        (uint8_t)(cc & 0x7Fu),
        (uint8_t)(val & 0x7Fu),
    };
    for (uint32_t p : kMidiPorts) {
        if (p != ex) P->midi_send(p, msg, 3u);
    }
}

static uint8_t encode_ch_param_cc(const ChannelParams &cp, uint8_t sub_idx)
{
    switch (sub_idx) {
    case 0u: return cp.amp_enabled ? (cp.amp < kMaxModelSlots ? cp.amp : kDefaultAmpSlot) : (uint8_t)kModelOff;
    case 1u: return (uint8_t)clampi(((int)cp.gate_tenths * 127 + 400) / 800, 0, 127);
    case 2u:
        if (cp.input_tenths == 0) return 85u;
        return (uint8_t)clampi((((int)cp.input_tenths + 240) * 127 + 180) / 360, 0, 127);
    case 3u:
        if (cp.out_permille == 800u) return 102u;
        return (uint8_t)clampi(((int)cp.out_permille * 127 + 500) / 1000, 0, 127);
    case 4u:
        if (cp.color_pct == 0) return 64u;
        return (uint8_t)clampi((((int)cp.color_pct + 100) * 127 + 100) / 200, 0, 127);
    case 5u: return (uint8_t)clampi(((int)cp.delay_pct * 127 + 50) / 100, 0, 127);
    default: return 0u;
    }
}

static uint8_t encode_eq_field_cc(uint8_t field, int value)
{
    if (field >= kEqFieldCount) return 0u;
    const EqField &spec = kEqFields[field];
    if (spec.unit == EqField::Hz) {
        const float ratio = resona_log2f((float)clampi(value, spec.min, spec.max) / (float)spec.min) /
                            resona_log2f((float)spec.max / (float)spec.min);
        return (uint8_t)clampi((int)(ratio * 127.0f + 0.5f), 0, 127);
    }
    if (spec.unit == EqField::Db) {
        if (value == 0) return 64u;
        return (uint8_t)clampi(((value + 24) * 127 + 24) / 48, 0, 127);
    }
    return (uint8_t)clampi(((value - 3) * 127 + 38) / 77, 0, 127);
}

static void mark_dirty(AppState *s)
{
    s->dirty = true;
    s->midi_state_dirty = true;
}

static size_t pack7_encode(const uint8_t *src, size_t len, uint8_t *dst)
{
    size_t out = 0u;
    for (size_t g = 0u; g < len; g += 7u) {
        size_t n = len - g;
        if (n > 7u) n = 7u;
        uint8_t prefix = 0u;
        for (size_t b = 0u; b < n; ++b) {
            if (src[g + b] & 0x80u) prefix |= (uint8_t)(1u << b);
        }
        dst[out++] = prefix;
        for (size_t b = 0u; b < n; ++b) {
            dst[out++] = src[g + b] & 0x7Fu;
        }
    }
    return out;
}

static size_t unpack7_decode(const uint8_t *src, size_t len, uint8_t *dst, size_t cap)
{
    size_t i = 0u, out = 0u;
    while (i < len && out < cap) {
        const uint8_t prefix = src[i++];
        for (size_t b = 0u; b < 7u && i < len && out < cap; ++b) {
            dst[out++] = (uint8_t)(src[i++] | (((prefix >> b) & 1u) << 7));
        }
    }
    return out;
}

static void put_u16_le(uint8_t *dst, uint16_t v)
{
    dst[0] = (uint8_t)(v & 0xFFu);
    dst[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static void put_u32_le(uint8_t *dst, uint32_t v)
{
    dst[0] = (uint8_t)(v & 0xFFu);
    dst[1] = (uint8_t)((v >> 8) & 0xFFu);
    dst[2] = (uint8_t)((v >> 16) & 0xFFu);
    dst[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static uint8_t encode_bf_idx(int32_t bf)
{
    return (bf <= 64) ? 0u : (bf <= 128 ? 1u : 2u);
}

static int32_t decode_bf_idx(uint8_t idx)
{
    return (idx == 0u) ? 64 : (idx == 1u ? 128 : 256);
}

static void send_state_sysex(AppState *s, uint32_t port)
{
    if (!P || !P->midi_send) return;
    uint8_t raw[91];
    memset(raw, 0, sizeof(raw));

    raw[0] = 3u;  // protocol v3 (30 slots, AMP/CAB ON/OFF, per-slot & per-channel accent colors)
    raw[1] = (uint8_t)((s->store.active_ch & 1u)
        | (s->muted ? 0x02u : 0u)
        | (s->store.config.bypass ? 0x04u : 0u)
        | (s->store.config.eq_enabled ? 0x08u : 0u)
        | (s->shared_pre ? 0x10u : 0u)
        | (s->graph_ready ? 0x20u : 0u)
        | (s->in_menu ? 0x40u : 0u)
        | (s->store.midi_thru ? 0x80u : 0u));
    raw[2] = s->store.cab_slot < kMaxModelSlots ? s->store.cab_slot : 0u;
    raw[3] = (uint8_t)((encode_bf_idx(s->block_frames) & 0x03u)
        | (s->store.cab_enabled ? 0x04u : 0u)
        | (s->store.ch[0].amp_enabled ? 0x08u : 0u)
        | (s->store.ch[1].amp_enabled ? 0x10u : 0u));
    raw[4] = s->in_level;
    raw[5] = s->out_level;
    raw[6] = s->cpu_pct > 127u ? 127u : s->cpu_pct;
    raw[7] = (uint8_t)(((uint8_t)s->match_phase & 0x0Fu)
        | ((s->match_target_ch & 1u) << 4)
        | (s->match_trim_active ? 0x20u : 0u)
        | (s->match_rec_valid ? 0x40u : 0u));

    for (int c = 0; c < 2; ++c) {
        uint8_t *p = &raw[8 + c * 10];
        const ChannelParams &cp = s->store.ch[c];
        p[0] = cp.amp < kMaxModelSlots ? cp.amp : kDefaultAmpSlot;
        put_u16_le(&p[1], (uint16_t)clampi(cp.gate_tenths, 0, 800));
        put_u16_le(&p[3], (uint16_t)(int16_t)clampi(cp.input_tenths, -240, 120));
        put_u16_le(&p[5], cp.out_permille <= 1000u ? cp.out_permille : 800u);
        p[7] = (uint8_t)clampi((int)cp.color_pct + 100, 0, 200);
        p[8] = cp.delay_pct <= 100u ? cp.delay_pct : 0u;
        p[9] = (c == 0) ? (uint8_t)(s->presets.active_preset & 0x0Fu) : 0u;
    }

    put_u16_le(&raw[28], s->match_rec_valid ? s->match_rec_permille : 0xFFFFu);

    for (uint8_t i = 0u; i < kEqFieldCount; ++i) {
        put_u16_le(&raw[30 + i * 2u], (uint16_t)(int16_t)s->store.config.eq[i]);
    }
    uint32_t nam_mask = 0u, ir_mask = 0u;
    for (uint32_t i = 0u; i < kMaxModelSlots; ++i) {
        if (s->nam_used[i]) nam_mask |= (1u << i);
        if (s->ir_used[i]) ir_mask |= (1u << i);
    }
    put_u32_le(&raw[50], nam_mask);
    put_u32_le(&raw[54], ir_mask);
    raw[58] = s->store.ch_color[0];
    raw[59] = s->store.ch_color[1];

    // Global settings (9 bytes at [60..68])
    int32_t v = 0;
    auto read_set = [&](uint32_t id, int32_t def_v) -> int32_t {
        int32_t out = def_v;
        if (P->setting_get && P->setting_get(id, &out) == RESONA_OK) return out;
        return def_v;
    };
    raw[60] = (uint8_t)clampi(read_set(RESONA_SETTING_VOLUME, 100), 0, 100);
    raw[61] = read_set(RESONA_SETTING_BYPASS, 0) ? 1u : 0u;
    raw[62] = (uint8_t)clampi(read_set(RESONA_SETTING_INPUT_GAIN, 0) + 20, 0, 40);
    raw[63] = read_set(RESONA_SETTING_LOOPBACK, 0) ? 1u : 0u;
    raw[64] = (uint8_t)clampi(read_set(RESONA_SETTING_USB_VOLUME, 100), 0, 100);
    raw[65] = read_set(RESONA_SETTING_BT_ENABLE, 1) ? 1u : 0u;
    raw[66] = (uint8_t)clampi(read_set(RESONA_SETTING_BT_VOLUME, 100), 0, 100);
    v = read_set(RESONA_SETTING_MIDI_CHANNEL, s->midi_channel);
    raw[67] = (uint8_t)clampi(v, 0, 16);
    raw[68] = encode_bf_idx(read_set(RESONA_SETTING_BLOCK_FRAMES, s->block_frames));

    // Global 5-band EQ (7 bytes at [69..75])
    uint32_t geq_en = 0u;
    int8_t geq_bands[5] = {0, 0, 0, 0, 0};
    int8_t geq_lvl = 0;
    if (P->global_eq_get) {
        P->global_eq_get(&geq_en, geq_bands, &geq_lvl);
    }
    raw[69] = geq_en ? 1u : 0u;
    for (int i = 0; i < 5; ++i) raw[70 + i] = (uint8_t)clampi((int)geq_bands[i] + 30, 0, 60);
    raw[75] = (uint8_t)clampi((int)geq_lvl + 24, 0, 48);

    // NAM per-slot default accent colors (15 bytes nibble-packed at [76..90])
    for (uint32_t i = 0u; i < 15u; ++i) {
        const uint8_t lo = s->store.nam_color[i * 2u] % kAccentCount;
        const uint8_t hi = s->store.nam_color[i * 2u + 1u] % kAccentCount;
        raw[76u + i] = (uint8_t)((lo & 0x0Fu) | ((hi & 0x0Fu) << 4));
    }

    uint8_t msg[144];
    msg[0] = 0xF0u;
    msg[1] = 0x7Du;
    msg[2] = 0x4Cu;  // 'L'
    msg[3] = 0x41u;  // 'A'
    msg[4] = 0x11u;  // STATE_SNAPSHOT
    const size_t packed = pack7_encode(raw, sizeof(raw), &msg[5]);
    msg[5u + packed] = 0xF7u;
    P->midi_send(port, msg, (uint32_t)(6u + packed));
}

static void send_preset_list_sysex(AppState *s, uint32_t port)
{
    if (!P || !P->midi_send) return;
    uint8_t raw[1u + kNumPresets * 16u];
    memset(raw, 0, sizeof(raw));
    raw[0] = s->presets.active_preset & 0x0Fu;
    for (uint32_t i = 0u; i < kNumPresets; ++i) {
        const TonePreset &tp = s->presets.slots[i];
        uint8_t *dst = &raw[1u + i * 16u];
        dst[0] = (uint8_t)((tp.valid ? 1u : 0u)
            | (tp.cab_enabled ? 2u : 0u)
            | (tp.ch[0].amp_enabled ? 4u : 0u)
            | (tp.ch[1].amp_enabled ? 8u : 0u));
        dst[1] = (uint8_t)((tp.active_ch & 1u) | (((tp.ch[1].amp < kMaxModelSlots ? tp.ch[1].amp : 0u) & 0x1Fu) << 1));
        dst[2] = tp.cab_slot < kMaxModelSlots ? tp.cab_slot : 0u;
        dst[3] = tp.ch[0].amp < kMaxModelSlots ? tp.ch[0].amp : 0u;
        for (uint32_t j = 0u; j < kPresetNameLen; ++j) {
            const uint8_t ch = (uint8_t)tp.name[j];
            dst[4u + j] = (ch >= 0x20u && ch <= 0x7Eu) ? ch : 0u;
        }
    }
    uint8_t msg[320];
    msg[0] = 0xF0u;
    msg[1] = 0x7Du;
    msg[2] = 0x4Cu;
    msg[3] = 0x41u;
    msg[4] = 0x12u;  // PRESET_LIST
    const size_t packed = pack7_encode(raw, sizeof(raw), &msg[5]);
    msg[5u + packed] = 0xF7u;
    P->midi_send(port, msg, (uint32_t)(6u + packed));
}

static void toggle_eq(AppState *s)
{
    const bool enable = !s->store.config.eq_enabled;
    if (s->config_post && g_fx.param(s->h_post, kPostEqEnable, enable ? 1.0f : 0.0f) == RESONA_OK) {
        s->store.config.eq_enabled = enable;
        send_midi_cc(s, 50u, enable ? 127u : 0u);
        mark_dirty(s);
    }
}

static void push_post_params(AppState *s)
{
    if (!s->h_post) return;
    push_post_channel_params(s);
    float cab_mode = 0.0f;
    if (s->store.cab_enabled && s->store.cab_slot < kMaxModelSlots) {
        const char *cname = s->ir_used[s->store.cab_slot] ? s->ir_names[s->store.cab_slot] : "";
        cab_mode = str_contains_ci(cname, "vintage") ? 2.0f : 1.0f;
    }
    g_fx.param(s->h_post, 3u, cab_mode);
    push_post_mute(s);
}

static void init_flat_nam(resona_effect_handle h)
{
    if (!h) return;
    // Neutral flat NAM settings: LEVEL 0dB (0.5), BASS/MID/TREBLE 5.0 (0.5)
    g_fx.param(h, 0u, 0.5f);
    g_fx.param(h, 1u, 0.5f);
    g_fx.param(h, 2u, 0.5f);
    g_fx.param(h, 3u, 0.5f);
}

static void init_flat_cab(resona_effect_handle h)
{
    if (!h) return;
    // Neutral flat Cab settings: LOW CUT min (0.0), HIGH CUT safe margin below Nyquist (0.92), LEVEL 0dB (0.5)
    g_fx.param(h, 0u, 0.0f);
    g_fx.param(h, 1u, 0.92f);
    g_fx.param(h, 2u, 0.5f);
}

static resona_effect_handle create_pre_pack()
{
    g_fx.clear_error();
    resona_effect_handle h = g_fx.pack("org.nslab.liteamp-box.fx.pre", "1.3.0");
    if (!h && g_fx.error() == RESONA_ERR_PACK_VERSION) {
        g_fx.clear_error();
        h = g_fx.pack("org.nslab.liteamp-box.fx.pre");
    }
    if (!h) {
        g_fx.clear_error();
        h = g_fx.pack("org.nslab.liteamp-pre", "0.9.0");
        if (!h && g_fx.error() == RESONA_ERR_PACK_VERSION) {
            g_fx.clear_error();
            h = g_fx.pack("org.nslab.liteamp-pre");
        }
    }
    return h;
}

static resona_effect_handle create_post_pack(bool *out_config_post)
{
    g_fx.clear_error();
    resona_effect_handle h = g_fx.pack("org.nslab.liteamp-box.fx.post", "1.3.0");
    if (!h && g_fx.error() == RESONA_ERR_PACK_VERSION) {
        g_fx.clear_error();
        h = g_fx.pack("org.nslab.liteamp-box.fx.post");
    }
    if (!h) {
        if (P && P->log) {
            char message[64];
            snprintf(message, sizeof(message), "LiteAmp: owned Post unavailable (%d)", g_fx.error());
            P->log(message);
        }
        g_fx.clear_error();
        h = g_fx.pack("org.nslab.liteamp-post", "0.9.2");
    }
    if (!h) {
        g_fx.clear_error();
        h = g_fx.pack("org.nslab.liteamp-post", "0.9.1");
    }
    if (!h) {
        g_fx.clear_error();
        h = g_fx.pack("org.nslab.liteamp-post", "0.9.0");
    }
    if (!h && (g_fx.error() == RESONA_ERR_PACK_VERSION || g_fx.error() == RESONA_ERR_PACK_ID)) {
        g_fx.clear_error();
        h = g_fx.pack("org.nslab.liteamp-post", "1.1.3");
    }
    if (out_config_post) *out_config_post = (h != 0u);
    if (!h && (g_fx.error() == RESONA_ERR_PACK_VERSION || g_fx.error() == RESONA_ERR_PACK_ID)) {
        g_fx.clear_error();
        h = g_fx.pack("org.nslab.liteamp-post", "1.0.0");
    }
    return h;
}

static void prepare_standby_nam(AppState *s)
{
    const ChannelParams &other = s->store.ch[s->store.active_ch ^ 1u];
    if (!other.amp_enabled) return;
    const uint8_t want = other.amp;
    if (!s->h_nam || s->loaded_amp == want || (s->h_standby_nam && s->standby_amp == want) ||
        s->refused_standby_amp == want) return;
    if (s->h_standby_nam && g_fx.destroy(s->h_standby_nam) != RESONA_OK) return;

    const uint32_t mid = (want < kMaxModelSlots && s->nam_used[want]) ? want : RESONA_EFFECT_AUTO_MODEL;
    g_fx.clear_error();
    s->h_standby_nam = g_fx.factory(RESONA_ENGINE_NAM, mid, 0u);
    if (!s->h_standby_nam) {
        s->refused_standby_amp = want;
        if (P->log) {
            char message[64];
            snprintf(message, sizeof(message), "LiteAmp: second NAM unavailable (%d)", g_fx.error());
            P->log(message);
        }
        return;
    }
    s->standby_amp = want;
    s->refused_standby_amp = 0xFFu;
    init_flat_nam(s->h_standby_nam);
    if (g_fx.enable(s->h_standby_nam, false) != RESONA_OK) {
        g_fx.destroy(s->h_standby_nam);
        s->h_standby_nam = 0u;
        s->refused_standby_amp = want;
        return;
    }

    if (s->h_fader[0] && s->h_fader[1]) return;
    for (uint8_t ch = 0u; ch < 2u; ++ch) {
        s->h_fader[ch] = create_pre_pack();
        if (!s->h_fader[ch] || g_fx.param(s->h_fader[ch], 4u, 1.0f) != RESONA_OK) break;
        if (g_fx.param(s->h_fader[ch], kPreActiveParam, 0.0f) != RESONA_OK) break;
        if (ch == 1u) return;
    }
    for (auto &fader : s->h_fader) {
        if (fader) g_fx.destroy(fader);
        fader = 0u;
    }
}

static bool can_overlap_nam(const AppState *s)
{
    if (!s->h_fader[0] || !s->h_fader[1] || !s->h_nam || s->block_frames <= 0) return false;
    resona_effects_status graph{};
    resona_effect_info nam{}, pre{};
    if (g_fx.status(&graph) != RESONA_OK || g_fx.info(s->h_nam, &nam) != RESONA_OK ||
        g_fx.info(s->h_pre[s->store.active_ch], &pre) != RESONA_OK || !graph.last_ticks || !nam.last_ticks) return false;
    const uint32_t period = static_cast<uint32_t>(s->block_frames) * 4000000u / 48000u;
    // Estimate the extra path from the live one, holding back 10% of a block for variation.
    return static_cast<uint64_t>(graph.last_ticks) + nam.last_ticks + pre.last_ticks < period * 7u / 10u;
}

static void exchange_nam_handles(AppState *s)
{
    const resona_effect_handle previous = s->h_nam;
    const uint8_t previous_amp = s->loaded_amp;
    s->h_nam = s->h_standby_nam;
    s->loaded_amp = s->standby_amp;
    s->h_standby_nam = previous;
    s->standby_amp = previous_amp;
}

// Replace the signal path without disconnecting the shared Post, capture, or backing playback.
static int commit_routes(AppState *s, bool wire_amp = true, bool keep_cab = false)
{
    const uint8_t act = s->store.active_ch & 1u;
    const bool act_amp_on = s->store.ch[act].amp_enabled != 0u;
    const bool other_amp_on = s->store.ch[act ^ 1u].amp_enabled != 0u;
    if (!s->graph_begun || !s->h_post || (wire_amp && (!s->h_pre[0] || !s->h_pre[1] || (act_amp_on && !s->h_nam)))) {
        return -1;
    }

    const bool share_pre = is_same_amp_model(s);
    const uint8_t pre_path = share_pre ? 0u : act;
    const bool use_cab = (s->store.cab_enabled != 0u) && (s->h_cab != 0u);
    const uint32_t post_stage = use_cab ? s->h_cab : s->h_post;
    const bool crossfade_nam = !share_pre && act_amp_on && other_amp_on && s->channel_switch == ChannelSwitch::NamOverlap;
    const bool has_faders = !share_pre && s->h_fader[0] && s->h_fader[1];
    const bool both = !share_pre && (crossfade_nam || (!has_faders && !s->fallback_triggered));

    resona_effect_handle ch_nam[2] = {0u, 0u};
    bool need_main_nam = false;
    bool need_standby_nam = false;
    if (wire_amp) {
        for (uint8_t ch = 0u; ch < 2u; ++ch) {
            if (!both && ch != pre_path) continue;
            if (crossfade_nam && ch != act) {
                ch_nam[ch] = s->h_standby_nam;
                if (ch_nam[ch]) need_standby_nam = true;
            } else if (s->store.ch[ch].amp_enabled != 0u) {
                if (s->h_nam && (ch == act || share_pre || !has_faders || s->loaded_amp == s->store.ch[ch].amp)) {
                    ch_nam[ch] = s->h_nam;
                    need_main_nam = true;
                } else if (s->h_standby_nam && s->standby_amp == s->store.ch[ch].amp) {
                    ch_nam[ch] = s->h_standby_nam;
                    need_standby_nam = true;
                }
            }
        }
    }

    g_fx.clear_routes();
    if (wire_amp && use_cab) {
        const int rc = g_fx.enable(s->h_cab, true);
        if (rc != RESONA_OK) return s->last_graph_err = rc;
    }
    if (wire_amp) {
        if (share_pre) {
            set_pre_channel(s, s->h_pre[0], s->store.ch[act]);
            const int rc = g_fx.param(s->h_pre[0], kPreActiveParam, 1.0f);
            if (rc != RESONA_OK) return s->last_graph_err = rc;
        }
        if (need_main_nam) {
            const int amp_rc = g_fx.enable(s->h_nam, true);
            if (amp_rc != RESONA_OK) return s->last_graph_err = amp_rc;
        }
        if (need_standby_nam) {
            const int rc = g_fx.enable(s->h_standby_nam, true);
            if (rc != RESONA_OK) return s->last_graph_err = rc;
        }
        for (uint8_t ch = 0u; ch < 2u; ++ch) {
            if (both || ch == pre_path) {
                const int rc = g_fx.enable(s->h_pre[ch], true);
                if (rc != RESONA_OK) return s->last_graph_err = rc;
            }
        }
        for (uint8_t ch = 0u; ch < 2u; ++ch) {
            if (both || ch == pre_path) {
                g_fx.connect(g_fx.Guitar, s->h_pre[ch], 1.0f);
                if (ch_nam[ch]) {
                    g_fx.connect(s->h_pre[ch], ch_nam[ch], 1.0f);
                    if (has_faders) {
                        g_fx.connect(ch_nam[ch], s->h_fader[ch], 1.0f);
                        g_fx.connect(s->h_fader[ch], post_stage, 1.0f);
                    }
                } else if (has_faders) {
                    g_fx.connect(s->h_pre[ch], s->h_fader[ch], 1.0f);
                    g_fx.connect(s->h_fader[ch], post_stage, 1.0f);
                } else {
                    g_fx.connect(s->h_pre[ch], post_stage, 1.0f);
                }
            }
        }
        if (!has_faders) {
            if (need_main_nam) g_fx.connect(s->h_nam, post_stage, 1.0f);
            if (need_standby_nam) g_fx.connect(s->h_standby_nam, post_stage, 1.0f);
        }
    }
    if (use_cab && (wire_amp || keep_cab)) {
        g_fx.connect(s->h_cab, s->h_post, 1.0f);
    }
    g_fx.output(s->h_post, 1.0f);
    g_fx.capture(s->h_post, 1.0f);
    if (config_bypass(s)) {
        g_fx.output(g_fx.Guitar, 1.0f);
        g_fx.capture(g_fx.Guitar, 1.0f);
    }

    // Preserve USB & Bluetooth stereo backing audio playback
    g_fx.connect(g_fx.Usb, g_fx.Output, 1.0f, 0, 0);
    g_fx.connect(g_fx.Usb, g_fx.Output, 1.0f, 1, 1);
    g_fx.connect(g_fx.Bluetooth, g_fx.Output, 1.0f, 0, 0);
    g_fx.connect(g_fx.Bluetooth, g_fx.Output, 1.0f, 1, 1);

    const int rc = g_fx.commit();
    s->last_graph_err = rc;
    // A rejected graph commit leaves the previously active graph untouched.
    if (rc == RESONA_OK) {
        s->graph_ready = wire_amp;
        s->shared_pre = wire_amp && share_pre;
        if (wire_amp && !both) g_fx.enable(s->h_pre[pre_path ^ 1u], false);
        if (wire_amp && s->h_nam && !need_main_nam) g_fx.enable(s->h_nam, false);
        if (wire_amp && s->h_cab && !use_cab) g_fx.enable(s->h_cab, false);
        if (s->h_standby_nam && !need_standby_nam) g_fx.enable(s->h_standby_nam, false);
    } else if (crossfade_nam) {
        g_fx.enable(s->h_standby_nam, false);
    }
    return rc;
}

// Build or update instances when active AMP or shared CAB model changes
static uint8_t g_post_retry = 0u;
static void rebuild_audio_engine(AppState *s, bool force_recreate)
{
    if (!P || !P->effects_begin) return;

    if (!s->graph_begun) {
        if (g_fx.begin(P) != 0) {
            s->last_graph_err = g_fx.error();
            s->graph_ready = false;
            return;
        }
        s->graph_begun = true;
    }

    const uint8_t act_ch = s->store.active_ch & 1u;
    const bool want_amp_on = s->store.ch[act_ch].amp_enabled != 0u;
    const uint8_t want_amp = s->store.ch[act_ch].amp;
    const bool want_cab_on = s->store.cab_enabled != 0u;
    const uint8_t want_cab = s->store.cab_slot;

    const bool replace_cab = force_recreate || (want_cab_on && (!s->h_cab || s->loaded_cab != want_cab));
    const bool replace_amp = force_recreate || (want_amp_on && (!s->h_nam || s->loaded_amp != want_amp));
    const bool need_unwire = replace_cab || replace_amp;

    const bool share_pre = is_same_amp_model(s);
    if (need_unwire || share_pre) s->channel_switch = ChannelSwitch::Idle;
    if (need_unwire && s->graph_ready) {
        if (commit_routes(s, false, !replace_cab) != RESONA_OK) {
            push_pre_active(s, 0u);
            push_pre_active(s, 1u);
            return;
        }
    }

    if (force_recreate) {
        if (s->h_nam) { g_fx.destroy(s->h_nam); s->h_nam = 0u; }
        if (s->h_standby_nam) { g_fx.destroy(s->h_standby_nam); s->h_standby_nam = 0u; }
        if (s->h_cab) { g_fx.destroy(s->h_cab); s->h_cab = 0u; }
        s->loaded_amp = 0xFFu;
        s->loaded_cab = 0xFFu;
        s->standby_amp = 0xFFu;
        s->refused_standby_amp = 0xFFu;
    }

    for (int c = 0; c < 2; ++c) {
        if (!s->h_pre[c]) {
            s->h_pre[c] = create_pre_pack();
        }
    }

    if (want_amp_on && (!s->h_nam || s->loaded_amp != want_amp)) {
        if (s->h_standby_nam && s->standby_amp == want_amp) {
            exchange_nam_handles(s);
        } else {
            if (s->h_nam) {
                g_fx.clear_error();
                g_fx.destroy(s->h_nam);
                s->h_nam = 0u;
                s->loaded_amp = 0xFFu;
            }
            const uint32_t mid = (want_amp < kMaxModelSlots && s->nam_used[want_amp]) ? want_amp : RESONA_EFFECT_AUTO_MODEL;
            g_fx.clear_error();
            s->h_nam = g_fx.factory(RESONA_ENGINE_NAM, mid, 0u);
            s->loaded_amp = want_amp;
            init_flat_nam(s->h_nam);
        }
    }

    if (want_cab_on && (!s->h_cab || s->loaded_cab != want_cab)) {
        if (s->h_cab) {
            g_fx.clear_error();
            g_fx.destroy(s->h_cab);
            s->h_cab = 0u;
            s->loaded_cab = 0xFFu;
        }
        const uint32_t cid = (want_cab < kMaxModelSlots && s->ir_used[want_cab]) ? want_cab : RESONA_EFFECT_AUTO_MODEL;
        g_fx.clear_error();
        s->h_cab = g_fx.factory(RESONA_ENGINE_CAB, cid, 0u);
        s->loaded_cab = want_cab;
        init_flat_cab(s->h_cab);
    }

    if (!s->h_post) {
        s->h_post = create_post_pack(&s->config_post);
        if (s->config_post) {
            for (uint8_t i = 0; i < kEqFieldCount; ++i) push_eq_field(s, i, s->store.config.eq[i]);
            g_fx.param(s->h_post, kPostEqEnable, (float)s->store.config.eq_enabled);
        }
        if (!s->h_post) {
            char msg[40] = "Post err ";
            int e = -g_fx.error(); int n = 9;
            if (e >= 10) msg[n++] = (char)(48 + e / 10);
            msg[n++] = (char)(48 + e % 10); msg[n] = 0;
            P->log(msg);
        }
    }

    const bool had_faders = s->h_fader[0] && s->h_fader[1];
    if (s->h_post && s->channel_switch != ChannelSwitch::NamOverlap) prepare_standby_nam(s);
    if (!share_pre) {
        for (uint8_t ch = 0u; ch < 2u; ++ch) {
            set_pre_channel(s, s->h_pre[ch], s->store.ch[ch]);
            push_pre_active(s, ch);
        }
    }
    push_post_params(s);
    int rc = commit_routes(s);
    if (rc != RESONA_OK && !had_faders && s->h_fader[0] && s->h_fader[1]) {
        // Try the same resident NAMs without the optional post-NAM fader nodes.
        for (auto &fader : s->h_fader) {
            g_fx.destroy(fader);
            fader = 0u;
        }
        push_pre_active(s, 0u);
        push_pre_active(s, 1u);
        rc = commit_routes(s);
    }
    if (rc != RESONA_OK && !share_pre && !s->fallback_triggered && !s->h_fader[0]) {
        s->fallback_triggered = true;
        if (commit_routes(s) != RESONA_OK) s->fallback_triggered = false;
    }
}

static void schedule_channel_switch(AppState *s)
{
    const uint32_t now = P->millis ? P->millis() : s->now_ms;
    s->switch_due = now + kChannelSwitchHoldMs;
    s->switch_timer_started = P->timer_start && P->timer_start(kTimerChannelSwitch, kChannelSwitchHoldMs, 1u) == RESONA_OK;
}

static void finish_channel_switch(AppState *s)
{
    const ChannelSwitch phase = s->channel_switch;
    s->channel_switch = ChannelSwitch::Idle;
    if (phase == ChannelSwitch::NamOverlap) {
        resona_effect_info target{}, previous{};
        if (g_fx.info(s->h_nam, &target) == RESONA_OK && target.fault &&
            g_fx.info(s->h_standby_nam, &previous) == RESONA_OK && !previous.fault) {
            exchange_nam_handles(s);
            s->store.active_ch ^= 1u;
            push_pre_active(s, 0u);
            push_pre_active(s, 1u);
            push_post_params(s);
            update_physical_led(s);
            set_toast(s, "NAM OVERLOAD", 2000u);
        }
        if (commit_routes(s) != RESONA_OK) g_fx.enable(s->h_standby_nam, false);
    } else if (phase == ChannelSwitch::FadeOut) {
        const uint8_t previous = s->store.active_ch;
        s->store.active_ch = s->pending_ch;
        const bool target_on = s->store.ch[s->pending_ch].amp_enabled != 0u;
        const uint8_t target_amp = s->store.ch[s->pending_ch].amp;
        if (!target_on) {
            if (commit_routes(s) != RESONA_OK) {
                s->store.active_ch = previous;
                commit_routes(s);
                set_toast(s, "AMP SWITCH FAILED", 2000u);
            }
            push_pre_active(s, 0u);
            push_pre_active(s, 1u);
            push_post_params(s);
        } else if (s->h_standby_nam && s->standby_amp == target_amp) {
            exchange_nam_handles(s);
            if (commit_routes(s) != RESONA_OK) {
                exchange_nam_handles(s);
                s->store.active_ch = previous;
                commit_routes(s);
                set_toast(s, "AMP SWITCH FAILED", 2000u);
            }
            push_pre_active(s, 0u);
            push_pre_active(s, 1u);
            push_post_params(s);
        } else {
            // Keep the shared Post running on the temporary routes while the single NAM is replaced.
            rebuild_audio_engine(s, false);
            if (!s->graph_ready || s->loaded_amp != target_amp) {
                s->store.active_ch = previous;
                rebuild_audio_engine(s, false);
                set_toast(s, "AMP SWITCH FAILED", 2000u);
            }
        }
        update_physical_led(s);
        trigger_channel_banner(s);
        if (s->store.active_ch != previous) {
            if (!s->switch_suppress_cc) send_midi_cc(s, 10u, s->store.active_ch ? 127u : 0u);
            mark_dirty(s);
        }
        s->switch_suppress_cc = false;
        s->dirty = true;
    }
}

static void switch_channel(AppState *s, uint8_t next_ch)
{
    next_ch &= 1u;
    if (s->channel_switch == ChannelSwitch::FadeOut) {
        if (next_ch != s->store.active_ch) return;
        s->channel_switch = ChannelSwitch::Idle;
        s->switch_suppress_cc = false;
        push_pre_active(s, 0u);
        push_pre_active(s, 1u);
        return;
    }
    if (s->store.active_ch == next_ch) return;

    const bool next_amp_on = s->store.ch[next_ch].amp_enabled != 0u;
    const bool cur_amp_on = s->store.ch[next_ch ^ 1u].amp_enabled != 0u;
    if (s->graph_ready && s->shared_pre && s->channel_switch == ChannelSwitch::Idle &&
        is_same_amp_model(s) && (!next_amp_on || s->loaded_amp == s->store.ch[next_ch].amp)) {
        s->store.active_ch = next_ch;
        push_pre_params(s, next_ch);
        push_post_channel_params(s);
        update_physical_led(s);
        trigger_channel_banner(s);
        send_midi_cc(s, 10u, next_ch ? 127u : 0u);
        mark_dirty(s);
        return;
    }

    const bool resident_target = next_amp_on && s->h_standby_nam && s->standby_amp == s->store.ch[next_ch].amp;
    if (!s->graph_ready) {
        s->channel_switch = ChannelSwitch::Idle;
        s->store.active_ch = next_ch;
        rebuild_audio_engine(s, false);
    } else if (cur_amp_on && resident_target && (s->channel_switch == ChannelSwitch::NamOverlap || can_overlap_nam(s))) {
        if (s->channel_switch != ChannelSwitch::NamOverlap) {
            s->channel_switch = ChannelSwitch::NamOverlap;
            if (commit_routes(s) != RESONA_OK) s->channel_switch = ChannelSwitch::Idle;
        }
        if (s->channel_switch == ChannelSwitch::NamOverlap) {
            exchange_nam_handles(s);
            s->store.active_ch = next_ch;
            push_pre_active(s, next_ch ^ 1u);
            push_pre_active(s, next_ch);
            push_post_params(s);
            schedule_channel_switch(s);
            update_physical_led(s);
            trigger_channel_banner(s);
            send_midi_cc(s, 10u, next_ch ? 127u : 0u);
            mark_dirty(s);
            return;
        }
    }

    if (s->store.active_ch == next_ch) {
        update_physical_led(s);
        trigger_channel_banner(s);
        send_midi_cc(s, 10u, next_ch ? 127u : 0u);
        mark_dirty(s);
        return;
    }
    if (resident_target || (next_amp_on && s->loaded_amp != s->store.ch[next_ch].amp) ||
        (next_amp_on != cur_amp_on) || (s->h_fader[0] && s->h_fader[1])) {
        s->pending_ch = next_ch;
        s->switch_suppress_cc = (s->midi_tx_exclude_port == kMidiSuppressCc);
        s->channel_switch = ChannelSwitch::FadeOut;
        push_pre_active(s, 0u);
        push_pre_active(s, 1u);
        schedule_channel_switch(s);
        return;
    }
    const uint8_t previous = s->store.active_ch;
    s->store.active_ch = next_ch;
    if (commit_routes(s) != RESONA_OK) {
        s->store.active_ch = previous;
        set_toast(s, "AMP SWITCH FAILED", 2000u);
        return;
    }
    if (!s->shared_pre) {
        push_pre_active(s, 0u);
        push_pre_active(s, 1u);
    }
    push_post_params(s);
    update_physical_led(s);
    trigger_channel_banner(s);
    send_midi_cc(s, 10u, next_ch ? 127u : 0u);
    mark_dirty(s);
}

static void toggle_mute(AppState *s)
{
    const bool was_bypassed = config_bypass(s);
    s->muted = !s->muted;
    if (s->graph_ready && was_bypassed != config_bypass(s) && commit_routes(s) != RESONA_OK) {
        s->muted = !s->muted;
        set_toast(s, "AUDIO ROUTE FAILED", 1800u);
        return;
    }
    push_post_mute(s);
    update_physical_led(s);
    set_toast(s, s->muted ? "MUTED" : "LIVE", 900u);
    send_midi_cc(s, 12u, s->muted ? 127u : 0u);
    mark_dirty(s);
}

static bool set_config_audio(AppState *s, bool in_menu, bool bypass)
{
    const bool was_open = s->in_menu;
    const bool old_mode = s->store.config.bypass;
    const bool was_bypassed = config_bypass(s);
    s->in_menu = in_menu;
    s->store.config.bypass = bypass;
    if (in_menu) push_post_mute(s);
    if (s->graph_ready && was_bypassed != config_bypass(s) && commit_routes(s) != RESONA_OK) {
        s->in_menu = was_open;
        s->store.config.bypass = old_mode;
        push_post_mute(s);
        set_toast(s, "AUDIO ROUTE FAILED", 1800u);
        return false;
    }
    if (!in_menu) push_post_mute(s);
    if (old_mode != bypass) send_midi_cc(s, 13u, bypass ? 127u : 0u);
    mark_dirty(s);
    return true;
}

static bool load_preset(AppState *s, uint8_t idx)
{
    idx &= 0x0Fu;
    const TonePreset &tp = s->presets.slots[idx];
    if (!tp.valid) return false;
    s->store.ch[0] = tp.ch[0];
    s->store.ch[1] = tp.ch[1];
    s->store.cab_slot = tp.cab_slot < kMaxModelSlots ? tp.cab_slot : kDefaultCabSlot;
    s->store.cab_enabled = tp.cab_enabled ? 1u : 0u;
    s->store.active_ch = tp.active_ch & 1u;
    s->presets.active_preset = idx;
    s->preset_cursor = idx;
    s->channel_switch = ChannelSwitch::Idle;
    if (s->config_post && s->h_post) send_match(s, MatchCommand::Clear);
    s->match_trim_active = false;
    s->match_rec_valid = false;
    s->match_result_view = false;
    if (!matching(s)) s->match_phase = MatchPhase::Ready;
    rebuild_audio_engine(s, false);
    update_physical_led(s);
    save_store(s);
    save_preset_bank(s);
    send_midi_cc(s, 17u, idx);
    mark_dirty(s);
    s->midi_presets_dirty = true;
    return true;
}

static void save_preset(AppState *s, uint8_t idx, const char *name, size_t name_len)
{
    idx &= 0x0Fu;
    TonePreset &tp = s->presets.slots[idx];
    tp.valid = 1u;
    tp.cab_slot = s->store.cab_slot < kMaxModelSlots ? s->store.cab_slot : kDefaultCabSlot;
    tp.cab_enabled = s->store.cab_enabled ? 1u : 0u;
    tp.active_ch = s->store.active_ch & 1u;
    tp.ch[0] = s->store.ch[0];
    tp.ch[1] = s->store.ch[1];
    if (name && name_len > 0u) {
        sanitize_preset_name(tp.name, name, name_len, idx);
    } else {
        sanitize_preset_name(tp.name, tp.name, kPresetNameLen, idx);
    }
    s->presets.active_preset = idx;
    s->preset_cursor = idx;
    save_store(s);
    save_preset_bank(s);
    send_midi_cc(s, 18u, idx);
    mark_dirty(s);
    s->midi_presets_dirty = true;
}

static void delete_preset(AppState *s, uint8_t idx)
{
    idx &= 0x0Fu;
    TonePreset &tp = s->presets.slots[idx];
    tp.valid = 0u;
    default_preset_name(tp.name, idx);
    save_preset_bank(s);
    mark_dirty(s);
    s->midi_presets_dirty = true;
}

static bool matching(const AppState *s)
{
    return s->match_phase >= MatchPhase::WaitA && s->match_phase <= MatchPhase::SampleB;
}

static int send_match(AppState *s, MatchCommand command)
{
    return g_fx.param(s->h_post, kPostMatchCommand, static_cast<float>(command));
}

static void clear_match_state(AppState *s)
{
    if (s->config_post && s->h_post && send_match(s, MatchCommand::Clear) == RESONA_OK) {
        s->match_phase = MatchPhase::Ready;
        s->match_trim_active = false;
        s->match_rec_valid = false;
        s->match_result_view = false;
        mark_dirty(s);
    }
}

static void stop_match(AppState *s, bool apply)
{
    const bool was_bypassed = config_bypass(s);
    const MatchCommand cmd = apply
        ? (s->match_target_ch == 1u ? MatchCommand::ApplyBtoA : MatchCommand::ApplyAtoB)
        : MatchCommand::Cancel;
    const int rc = send_match(s, cmd);
    s->match_phase = apply && rc == RESONA_OK ? MatchPhase::Done : MatchPhase::Failed;
    if (s->match_phase == MatchPhase::Done) {
        s->match_trim_active = true;
        if (s->match_out_cnt[0] > 0u && s->match_out_cnt[1] > 0u) {
            const float avg_a = (float)s->match_out_sum[0] / (float)s->match_out_cnt[0];
            const float avg_b = (float)s->match_out_sum[1] / (float)s->match_out_cnt[1];
            const float diff_db = (avg_a - avg_b) * 6.0f;
            const float raw_adj = (s->match_target_ch == 1u) ? diff_db : -diff_db;
            const float adj_db = (raw_adj < -24.0f) ? -24.0f : (raw_adj > 24.0f ? 24.0f : raw_adj);
            const int delta_half = (int)(adj_db * 2.0f + (adj_db >= 0.0f ? 0.5f : -0.5f));
            const uint8_t tch = s->match_target_ch & 1u;
            const float cur_db = output_permille_to_db(s->store.ch[tch].out_permille);
            s->match_rec_ch = tch;
            s->match_rec_delta_half = (int16_t)delta_half;
            s->match_rec_permille = db_to_output_permille(cur_db + (float)delta_half * 0.5f);
            s->match_rec_valid = true;
        } else {
            s->match_rec_valid = false;
        }
    } else {
        s->match_trim_active = false;
        s->match_rec_valid = false;
    }
    s->match_result_view = s->in_menu && s->config_page == ConfigPage::Match;
    if (!s->in_menu && s->match_phase == MatchPhase::Done && s->match_rec_valid) {
        char rec_val[16];
        format_output_db(rec_val, sizeof(rec_val), s->match_rec_permille, false);
        char toast_msg[28];
        snprintf(toast_msg, sizeof(toast_msg), "SET CH %c OUT %sdB", s->match_rec_ch == 1u ? 'B' : 'A', rec_val);
        set_toast(s, toast_msg, 4500u);
    }
    push_post_mute(s);
    if (s->graph_ready && was_bypassed != config_bypass(s)) commit_routes(s);
    switch_channel(s, s->match_return_ch);
    mark_dirty(s);
}

static void set_config_page(AppState *s, ConfigPage page)
{
    const bool eq_was_open = s->config_page == ConfigPage::Eq;
    const bool eq_is_open = page == ConfigPage::Eq;
    if (eq_was_open != eq_is_open && P->input_config) {
        P->input_config(RESONA_INPUT_CUSTOMIZE, eq_is_open ? RESONA_INPUT_DOUBLE : 0u);
    }
    s->config_page = page;
    s->dirty = true;
}

static void close_config(AppState *s)
{
    if (matching(s)) stop_match(s, false);
    s->match_result_view = false;
    if (set_config_audio(s, false, s->store.config.bypass)) set_config_page(s, ConfigPage::Menu);
}

static void start_match(AppState *s, uint8_t target_ch)
{
    s->match_target_ch = target_ch & 1u;
    s->match_result_view = false;
    if (!s->graph_ready || !s->config_post || !P->meters ||
        s->store.ch[0].out_permille == 0u || s->store.ch[1].out_permille == 0u) {
        s->match_phase = MatchPhase::Failed;
        s->match_trim_active = false;
        s->match_rec_valid = false;
        s->match_result_view = s->in_menu && s->config_page == ConfigPage::Match;
        mark_dirty(s);
        return;
    }
    const bool was_bypassed = config_bypass(s);
    s->match_return_ch = s->store.active_ch;
    s->match_started = s->now_ms;
    s->match_signal_ms = 0u;
    s->match_out_sum[0] = s->match_out_sum[1] = 0u;
    s->match_out_cnt[0] = s->match_out_cnt[1] = 0u;
    s->match_trim_active = false;
    s->match_rec_valid = false;
    s->match_phase = MatchPhase::WaitA;
    if (s->graph_ready && was_bypassed != config_bypass(s)) commit_routes(s);
    push_post_mute(s);
    switch_channel(s, 0u);
    if (s->h_post && s->config_post) g_fx.param(s->h_post, kPostMatchChannel, 0.0f);
    mark_dirty(s);
}

static void advance_match(AppState *s, uint32_t ms)
{
    if (!matching(s)) return;
    const bool channel_b = s->match_phase == MatchPhase::WaitB || s->match_phase == MatchPhase::SampleB;
    const bool waiting = s->match_phase == MatchPhase::WaitA || s->match_phase == MatchPhase::WaitB;
    const uint32_t elapsed = s->now_ms - s->match_started;
    if (waiting) {
        if (elapsed >= 2000u) {
            stop_match(s, false);
        } else if (elapsed >= kMatchSettleMs && s->channel_switch == ChannelSwitch::Idle &&
                   s->store.active_ch == (channel_b ? 1u : 0u)) {
            if (s->h_post && s->config_post) g_fx.param(s->h_post, kPostMatchChannel, channel_b ? 1.0f : 0.0f);
            if (send_match(s, channel_b ? MatchCommand::StartB : MatchCommand::StartA) != RESONA_OK) {
                stop_match(s, false);
                return;
            }
            s->match_started = s->now_ms;
            s->match_signal_ms = 0u;
            s->match_phase = channel_b ? MatchPhase::SampleB : MatchPhase::SampleA;
            mark_dirty(s);
        }
        return;
    }

    if (s->in_level > 0u || s->out_level > 0u) {
        s->match_signal_ms += ms < 50u ? ms : 50u;
        const uint8_t ch = channel_b ? 1u : 0u;
        s->match_out_sum[ch] += s->out_level;
        s->match_out_cnt[ch] += 1u;
    }
    if (elapsed >= kMatchListenMs) {
        if (s->match_signal_ms < 350u) {
            stop_match(s, false);
        } else if (channel_b) {
            stop_match(s, true);
        } else {
            if (send_match(s, MatchCommand::Pause) != RESONA_OK) {
                stop_match(s, false);
                return;
            }
            s->match_started = s->now_ms;
            s->match_phase = MatchPhase::WaitB;
            switch_channel(s, 1u);
            mark_dirty(s);
        }
    }
}

static uint8_t step_slot_list(uint8_t cur, int delta, const uint8_t *avail, uint8_t avail_count)
{
    if (avail_count > 0u && avail) {
        int found = -1;
        for (uint8_t i = 0u; i < avail_count; ++i) {
            if (avail[i] == cur) {
                found = (int)i;
                break;
            }
        }
        if (found >= 0) {
            int next = (found + delta) % (int)avail_count;
            if (next < 0) next += (int)avail_count;
            return avail[next];
        }
        return delta >= 0 ? avail[0] : avail[avail_count - 1u];
    }
    int next = ((int)cur + delta) % (int)kMaxModelSlots;
    if (next < 0) next += (int)kMaxModelSlots;
    return (uint8_t)next;
}

static void emit_focus_midi_cc(AppState *s, uint8_t focus_item)
{
    const uint8_t act = s->store.active_ch & 1u;
    const ChannelParams &cp = s->store.ch[act];
    if (focus_item == FOC_CAB) {
        send_midi_cc(s, 11u, s->store.cab_enabled ? s->store.cab_slot : (uint8_t)kModelOff);
        return;
    }
    const uint8_t sub = (focus_item == FOC_AMP) ? 0u : (uint8_t)(focus_item - 1u);
    if (sub < 6u) {
        send_midi_cc(s, (uint8_t)((act == 0u ? 30u : 40u) + sub), encode_ch_param_cc(cp, sub));
    }
}

static void reset_focused_control(AppState *s)
{
    const uint8_t act = s->store.active_ch & 1u;
    ChannelParams &cp = s->store.ch[act];
    switch (s->focus) {
    case FOC_AMP:
        cp.amp_enabled = cp.amp_enabled ? 0u : 1u;
        rebuild_audio_engine(s, false);
        update_physical_led(s);
        set_toast(s, cp.amp_enabled ? "AMP ON" : "AMP OFF", 700u);
        send_midi_cc(s, (uint8_t)(act == 0u ? 36u : 46u), cp.amp_enabled ? 127u : 0u);
        break;
    case FOC_CAB:
        s->store.cab_enabled = s->store.cab_enabled ? 0u : 1u;
        rebuild_audio_engine(s, false);
        set_toast(s, s->store.cab_enabled ? "CAB ON" : "CAB OFF", 700u);
        send_midi_cc(s, 27u, s->store.cab_enabled ? 127u : 0u);
        break;
    case FOC_GATE:
        cp.gate_tenths = 0;
        push_pre_params(s, s->store.active_ch);
        break;
    case FOC_INPUT:
        cp.input_tenths = 0;
        push_pre_params(s, s->store.active_ch);
        break;
    case FOC_OUTPUT:
        cp.out_permille = 800u;  // 0.0 dB
        push_post_params(s);
        break;
    case FOC_COLOR:
        cp.color_pct = 0;
        push_post_params(s);
        break;
    case FOC_DELAY:
        cp.delay_pct = 0u;
        push_post_params(s);
        break;
    default:
        return;
    }
    emit_focus_midi_cc(s, s->focus);
    mark_dirty(s);
}

static uint8_t enc2_accel_tier(AppState *s, int delta, uint32_t now_ms, uint8_t tag)
{
    const uint32_t t = now_ms ? now_ms : ((P && P->millis) ? P->millis() : s->now_ms);
    const int8_t dir = (delta >= 0) ? 1 : -1;
    const int abs_d = delta < 0 ? -delta : delta;
    uint8_t tier = 0u;
    if (dir != s->enc2_last_dir || tag != s->enc2_focus_tag) {
        s->enc2_streak = 0u;
    } else {
        const uint32_t dt = t - s->enc2_last_turn_ms;
        if (dt >= 180u) {
            s->enc2_streak = 0u;
        } else {
            if (dt < 30u && s->enc2_streak >= 3u) tier = 3u;
            else if (dt < 55u && s->enc2_streak >= 1u) tier = 2u;
            else if (dt < 105u) tier = 1u;
            if (s->enc2_streak < 8u) ++s->enc2_streak;
        }
    }
    if (abs_d >= 3) tier = 3u;
    else if (abs_d >= 2 && tier < 2u) tier = 2u;
    s->enc2_last_turn_ms = t;
    s->enc2_last_dir = dir;
    s->enc2_focus_tag = tag;
    return tier;
}

static void adjust_focused_control(AppState *s, int delta, uint32_t now_ms = 0u)
{
    if (delta == 0) return;
    const uint8_t act = s->store.active_ch & 1u;
    ChannelParams &cp = s->store.ch[act];
    const int dir = delta > 0 ? 1 : -1;
    const uint8_t tier = (s->focus == FOC_AMP || s->focus == FOC_CAB)
        ? 0u
        : enc2_accel_tier(s, delta, now_ms, s->focus);
    switch (s->focus) {
    case FOC_AMP: {
        const bool was_off = cp.amp_enabled == 0u;
        cp.amp_enabled = 1u;
        cp.amp = step_slot_list(cp.amp, delta, s->nam_avail, s->nam_avail_count);
        rebuild_audio_engine(s, false);
        update_physical_led(s);
        if (was_off) send_midi_cc(s, (uint8_t)(act == 0u ? 36u : 46u), 127u);
        break;
    }
    case FOC_CAB: {
        const bool was_off = s->store.cab_enabled == 0u;
        s->store.cab_enabled = 1u;
        s->store.cab_slot = step_slot_list(s->store.cab_slot, delta, s->ir_avail, s->ir_avail_count);
        rebuild_audio_engine(s, false);
        if (was_off) send_midi_cc(s, 27u, 127u);
        break;
    }
    case FOC_GATE: {
        static constexpr int kSteps[4] = {5, 15, 30, 60};
        cp.gate_tenths = (int16_t)clampi((int)cp.gate_tenths + dir * kSteps[tier], 0, 800);
        push_pre_params(s, s->store.active_ch);
        break;
    }
    case FOC_INPUT: {
        static constexpr int kSteps[4] = {1, 5, 10, 25};
        cp.input_tenths = (int16_t)clampi((int)cp.input_tenths + dir * kSteps[tier], -240, 120);
        push_pre_params(s, s->store.active_ch);
        break;
    }
    case FOC_OUTPUT: {
        // +側 (0..+24 dB) は傾きが 3 倍のため、帯域別に刻み幅を補正して dB 感覚を均等化する
        static constexpr int kPosSteps[4] = {1, 4, 10, 25};
        static constexpr int kNegSteps[4] = {3, 12, 30, 70};
        const int step = (cp.out_permille >= 800u && (cp.out_permille > 800u || dir > 0))
            ? kPosSteps[tier]
            : kNegSteps[tier];
        cp.out_permille = (uint16_t)clampi((int)cp.out_permille + dir * step, 0, 1000);
        push_post_params(s);
        break;
    }
    case FOC_COLOR: {
        static constexpr int kSteps[4] = {1, 3, 6, 12};
        cp.color_pct = (int8_t)clampi((int)cp.color_pct + dir * kSteps[tier], -100, 100);
        push_post_params(s);
        break;
    }
    case FOC_DELAY: {
        static constexpr int kSteps[4] = {1, 3, 6, 12};
        cp.delay_pct = (uint8_t)clampi((int)cp.delay_pct + dir * kSteps[tier], 0, 100);
        push_post_params(s);
        break;
    }
    default:
        return;
    }
    emit_focus_midi_cc(s, s->focus);
    mark_dirty(s);
}

// ---- Drawing helpers --------------------------------------------------------

static void draw_text13(const resona_ui *ui, const AppState *s, int32_t x, int32_t y, uint16_t col, const char *txt)
{
    if (s->font13_ok) {
        resona_ui_text_font(ui, x, y, 1u, col, txt, &kFontChakra13);
    } else {
        ui->text(ui->ctx, x, y + 3, 1u, col, txt);
    }
}

static void draw_text10(const resona_ui *ui, const AppState *s, int32_t x, int32_t y, uint16_t col, const char *txt)
{
    if (s->font10_ok) {
        resona_ui_text_font(ui, x, y, 1u, col, txt, &kFontChakra10);
    } else {
        ui->text(ui->ctx, x, y + 2, 1u, col, txt);
    }
}

static int32_t text10_w(const AppState *s, const char *txt)
{
    if (s->font10_ok) {
        const int32_t w = resona_font_text_advance(&kFontChakra10, 1u, txt);
        if (w >= 0) return w;
    }
    int32_t len = 0;
    while (txt && txt[len]) ++len;
    return len * 6;
}

static int32_t text13_w(const AppState *s, const char *txt)
{
    if (s->font13_ok) {
        const int32_t w = resona_font_text_advance(&kFontChakra13, 1u, txt);
        if (w >= 0) return w;
    }
    int32_t len = 0;
    while (txt && txt[len]) ++len;
    return len * 6;
}

static void draw_box_frame(const resona_ui *ui, int32_t x, int32_t y, int32_t w, int32_t h, uint16_t bg, uint16_t border, int32_t thick = 1)
{
    ui->rect(ui->ctx, x, y, w, h, bg);
    ui->rect(ui->ctx, x, y, w, thick, border);
    ui->rect(ui->ctx, x, y + h - thick, w, thick, border);
    ui->rect(ui->ctx, x, y, thick, h, border);
    ui->rect(ui->ctx, x + w - thick, y, thick, h, border);
}

static void draw_lock_icon(const resona_ui *ui, int32_t x, int32_t y, uint16_t col, uint16_t bg)
{
    // 11x12 padlock glyph: rounded top shackle + solid body + keyhole
    ui->rect(ui->ctx, x + 3, y, 5, 2, col);
    ui->rect(ui->ctx, x + 2, y + 1, 2, 4, col);
    ui->rect(ui->ctx, x + 7, y + 1, 2, 4, col);
    ui->rect(ui->ctx, x + 1, y + 5, 9, 7, col);
    ui->rect(ui->ctx, x + 5, y + 7, 1, 3, bg);
}

static void draw_vertical_meter(const resona_ui *ui, int32_t x, uint8_t level, bool clip_hold, uint16_t accent, uint16_t accent_dim)
{
    // 10 segments from y=24 down to y=148 (height 124)
    const int32_t seg_h = 10;
    const int32_t gap = 2;
    const int32_t top_y = 26;
    const uint16_t off_col = rgb565(26, 31, 40);
    const uint16_t clip_col = rgb565(255, 52, 72);

    for (int seg = 0; seg < 10; ++seg) {
        // seg 0 is top (CLIP), seg 9 is bottom
        const int idx_from_bottom = 9 - seg;
        const int32_t sy = top_y + seg * (seg_h + gap);
        uint16_t c = off_col;
        if (seg == 0) {
            if (clip_hold || level >= 9u) c = clip_col;
        } else if ((int)level > idx_from_bottom) {
            c = (idx_from_bottom >= 6) ? accent : accent_dim;
        }
        ui->rect(ui->ctx, x, sy, 8, seg_h, c);
    }
}

static void draw_knob_face(const resona_ui *ui, int32_t cx, int32_t cy, int32_t r,
                           float norm01, bool focused, uint16_t accent, uint16_t accent_dim)
{
    if (norm01 < 0.0f) norm01 = 0.0f;
    if (norm01 > 1.0f) norm01 = 1.0f;

    const uint16_t ring_base = focused ? accent : rgb565(52, 62, 78);
    const uint16_t body_col = focused ? rgb565(28, 35, 48) : rgb565(20, 25, 34);
    if (ui->ext == RESONA_UI_EXT_MAGIC && ui->ellipse_fill && ui->ellipse && ui->dots && ui->line) {
        ui->ellipse_fill(ui->ctx, cx, cy, r, r, body_col);
        ui->ellipse(ui->ctx, cx, cy, r, r, ring_base);
        if (focused) {
            ui->ellipse(ui->ctx, cx, cy, r + 2, r + 2, accent);
        }
        // Arc of 13 LED dots from 225 deg (-135) sweeping 270 deg
        const uint32_t lit = (uint32_t)(norm01 * 13.0f + 0.5f);
        ui->dots(ui->ctx, cx, cy, r + 5, r + 5, 225, 270, 13u, 13u, 2u, rgb565(36, 43, 56));
        if (lit > 0u) {
            ui->dots(ui->ctx, cx, cy, r + 5, r + 5, 225, 270, 13u, lit, 2u, focused ? accent : accent_dim);
        }
        // Pointer line
        const float deg = 225.0f + 270.0f * norm01;
        const float rad = (deg - 90.0f) * (RESONA_PI / 180.0f);
        const int32_t px = cx + (int32_t)(resona_cosf(rad) * (float)(r - 3));
        const int32_t py = cy + (int32_t)(resona_sinf(rad) * (float)(r - 3));
        ui->line(ui->ctx, cx, cy, px, py, focused ? rgb565(255, 255, 255) : accent);
    } else {
        draw_box_frame(ui, cx - r + 1, cy - r + 1, 2 * (r - 1), 2 * (r - 1),
                       body_col, ring_base, focused ? 2 : 1);
    }
}

static void draw_knob_dial(const resona_ui *ui, const AppState *s, int32_t cx, int32_t cy,
                           float norm01, bool focused, bool bipolar,
                           const char *label, const char *val_str,
                           uint16_t accent, uint16_t accent_dim)
{
    draw_knob_face(ui, cx, cy, 17, norm01, focused, accent, accent_dim);
    (void)bipolar;
    const uint16_t lbl_col = focused ? accent : rgb565(138, 150, 170);
    const uint16_t val_col = focused ? rgb565(245, 248, 255) : rgb565(205, 214, 228);

    const int32_t lw = text10_w(s, label);
    draw_text10(ui, s, cx - lw / 2, cy + 22, lbl_col, label);

    const int32_t vw = text10_w(s, val_str);
    draw_text10(ui, s, cx - vw / 2, cy + 34, val_col, val_str);

    if (focused) {
        ui->rect(ui->ctx, cx - 18, cy + 47, 36, 2, accent);
    }
}

static constexpr uint8_t kConfigVisibleRows = 3u;

static void draw_config_frame(const resona_ui *ui, uint16_t accent, const char *title, const char *hint,
                              unsigned page = 0u, unsigned pages = 1u)
{
    ui->clear(ui->ctx, rgb565(12, 15, 20));
    draw_box_frame(ui, 12, 10, 296, 152, rgb565(16, 20, 28), accent, 2);
    ui->text(ui->ctx, 24, 21, 2u, rgb565(245, 248, 255), title);
    if (pages > 1u) {
        char marker[12];
        snprintf(marker, sizeof(marker), "%u/%u", page + 1u, pages);
        const int32_t x = 296 - static_cast<int32_t>(strlen(marker)) * 12;
        ui->text(ui->ctx, x, 21, 2u, rgb565(172, 188, 211), marker);
    }
    ui->rect(ui->ctx, 22, 40, 276, 1, rgb565(55, 66, 81));
    if (hint) ui->text(ui->ctx, 24, 148, 1u, rgb565(172, 188, 211), hint);
}

static void draw_config_row_at(const resona_ui *ui, uint16_t accent, int32_t y, int32_t h, bool selected,
                               const char *label, const char *value)
{
    if (selected) {
        ui->rect(ui->ctx, 20, y, 280, h, rgb565(42, 52, 67));
        ui->rect(ui->ctx, 20, y, 4, h, accent);
    }
    const uint16_t color = selected ? rgb565(249, 251, 255) : rgb565(172, 188, 211);
    const int32_t ty = y + (h - 14) / 2;
    ui->text(ui->ctx, 30, ty, 2u, color, label);
    const int32_t x = 294 - static_cast<int32_t>(strlen(value)) * 12;
    ui->text(ui->ctx, x, ty, 2u, color, value);
}

static void draw_config_row(const resona_ui *ui, uint16_t accent, uint8_t row, bool selected,
                            const char *label, const char *value)
{
    draw_config_row_at(ui, accent, 45 + (int32_t)row * 32, 28, selected, label, value);
}

static void draw_centered_text(const resona_ui *ui, int32_t cx, int32_t y, uint32_t scale,
                               uint16_t color, const char *text)
{
    const int32_t half_width = static_cast<int32_t>(strlen(text) * scale * 3u);
    ui->text(ui->ctx, cx - half_width, y, scale, color, text);
}

static void format_eq_gain(char *text, size_t size, int half_db, const char *unit)
{
    const int magnitude = half_db < 0 ? -half_db : half_db;
    const char *sign = half_db < 0 ? "-" : (half_db > 0 ? "+" : "");
    snprintf(text, size, "%s%d.%d%s", sign, magnitude / 2, (magnitude % 2) * 5, unit);
}

static void draw_eq_settings(const resona_ui *ui, const AppState *s, uint16_t accent)
{
    draw_config_frame(ui, accent, "GLOBAL EQ", nullptr);
    const uint16_t bright = rgb565(245, 248, 255);
    const uint16_t subdued = rgb565(172, 188, 211);
    const char *status = !s->config_post ? "NO POST" : (s->store.config.eq_enabled ? "EQ ON" : "EQ OFF");
    const int32_t status_x = 296 - static_cast<int32_t>(strlen(status)) * 12;
    ui->text(ui->ctx, status_x, 21, 2u, s->store.config.eq_enabled && s->config_post ? bright : subdued, status);

    const EqSelection selected = eq_selection(s->eq_row);
    for (uint8_t band = 0; band < kEqBandCount; ++band) {
        const int32_t x = 23 + 69 * band;
        const bool focused = band == selected.band;
        const uint16_t color = focused ? bright : subdued;
        ui->rect(ui->ctx, x, 43, 66, 28, focused ? rgb565(43, 55, 72) : rgb565(24, 30, 41));
        if (focused) ui->rect(ui->ctx, x, 69, 66, 2, accent);
        draw_centered_text(ui, x + 33, 46, 2u, color, kEqBands[band].tab);
        char gain[12];
        format_eq_gain(gain, sizeof(gain), s->store.config.eq[kEqBands[band].first_field + 1u], " dB");
        draw_centered_text(ui, x + 33, 61, 1u, color, gain);
    }

    const EqBand &band = kEqBands[selected.band];
    for (uint8_t dial = 0; dial < band.fields; ++dial) {
        const uint8_t field = band.first_field + dial;
        const EqField &spec = kEqFields[field];
        const int value = s->store.config.eq[field];
        const bool focused = dial == selected.dial;
        const int32_t x = band.fields == 2u ? 101 + 118 * dial : 68 + 92 * dial;
        const uint16_t color = focused ? bright : subdued;
        float position = (float)(value - spec.min) / (float)(spec.max - spec.min);
        const char *label;
        char text[12];
        if (spec.unit == EqField::Hz) {
            label = "FREQ (Hz)";
            position = resona_log2f((float)value / spec.min) / resona_log2f((float)spec.max / spec.min);
            snprintf(text, sizeof(text), "%d", value);
        } else if (spec.unit == EqField::Db) {
            label = "GAIN (dB)";
            format_eq_gain(text, sizeof(text), value, "");
        } else {
            label = "Q";
            snprintf(text, sizeof(text), "%d.%d", value / 10, value % 10);
        }
        draw_knob_face(ui, x, 97, 17, position, focused, accent, subdued);
        draw_centered_text(ui, x, 121, 1u, color, label);
        draw_centered_text(ui, x, 131, 2u, color, text);
    }
    ui->text(ui->ctx, 24, 145, 1u, subdued, "KNOB:SEL   FSW TURN:ADJ CLICK:EQ");
    ui->text(ui->ctx, 24, 153, 1u, subdued, "2X:RESET   HOLD KNOB:BACK FSW:HOME");
}

static void draw_match_settings(const resona_ui *ui, const AppState *s, uint16_t accent)
{
    if (matching(s)) {
        draw_config_frame(ui, accent, "GAIN MATCH", "KNOB:TURN/CLICK   HOLD KNOB/FSW:EXIT");
        const char *status = "MEASURING";
        switch (s->match_phase) {
        case MatchPhase::WaitA: status = "GET READY FOR CH A"; break;
        case MatchPhase::SampleA: status = "CH A  PLAY NOW"; break;
        case MatchPhase::WaitB: status = "GET READY FOR CH B"; break;
        case MatchPhase::SampleB: status = "CH B  REPEAT PHRASE"; break;
        default: break;
        }
        ui->text(ui->ctx, 30, 56, 2u, rgb565(245, 248, 255), status);
        const char *target = (s->match_target_ch == 1u)
            ? "TARGET: ADJUST B TO A"
            : "TARGET: ADJUST A TO B";
        ui->text(ui->ctx, 30, 88, 1u, accent, target);
        char meters[40];
        snprintf(meters, sizeof(meters), "%s   IN:%u/9  OUT:%u/9",
                 s->muted ? "AUDIO:MUTED" : "AUDIO:LIVE ",
                 (unsigned)s->in_level, (unsigned)s->out_level);
        ui->text(ui->ctx, 30, 112, 1u,
                 s->muted ? rgb565(255, 80, 96) : rgb565(172, 188, 211), meters);
        return;
    }

    if (s->match_result_view) {
        const uint16_t mint = rgb565(40, 224, 165);
        const uint16_t fail_red = rgb565(255, 80, 96);
        const uint16_t bright = rgb565(245, 248, 255);
        const uint16_t silver = rgb565(205, 218, 235);
        const uint16_t muted_col = rgb565(138, 154, 176);

        if (s->match_phase == MatchPhase::Done) {
            draw_config_frame(ui, accent, "MATCH RESULT", "KNOB:BACK  FSW:SET OUT  HOLD:EXIT");
            const int32_t bx = 296 - 4 * 12;
            ui->text(ui->ctx, bx, 21, 2u, mint, "DONE");

            if (s->match_rec_valid) {
                const uint8_t tch = s->match_rec_ch & 1u;
                char line1[24];
                snprintf(line1, sizeof(line1), "SET CH %c OUTPUT", tch == 1u ? 'B' : 'A');
                draw_centered_text(ui, 160, 46, 2u, bright, line1);

                draw_box_frame(ui, 30, 65, 260, 32, rgb565(22, 34, 42), mint, 1);
                char rec_str[16];
                format_output_db(rec_str, sizeof(rec_str), s->match_rec_permille, true);
                draw_centered_text(ui, 160, 71, 3u, mint, rec_str);

                char now_str[16];
                format_output_db(now_str, sizeof(now_str), s->store.ch[tch].out_permille, false);
                const int d_mag = s->match_rec_delta_half < 0 ? -s->match_rec_delta_half : s->match_rec_delta_half;
                char line3[32];
                snprintf(line3, sizeof(line3), "NOW %s (%s%d.%ddB)",
                         now_str,
                         s->match_rec_delta_half < 0 ? "-" : "+", d_mag / 2, (d_mag % 2) * 5);
                draw_centered_text(ui, 160, 104, 2u, silver, line3);
                draw_centered_text(ui, 160, 128, 1u, muted_col, "LIVE TRIM ON (FSW TO EDIT)");
            } else {
                draw_centered_text(ui, 160, 58, 2u, bright, "LIVE TRIM APPLIED");
                draw_centered_text(ui, 160, 86, 2u, accent,
                                   s->match_target_ch == 1u ? "CH B MATCHED TO A" : "CH A MATCHED TO B");
                draw_centered_text(ui, 160, 116, 1u, muted_col, "METER TOO LOW FOR dB ESTIMATE");
            }
        } else {
            draw_config_frame(ui, accent, "MATCH RESULT", "KNOB:RETRY       HOLD KNOB/FSW:EXIT");
            const int32_t bx = 296 - 6 * 12;
            ui->text(ui->ctx, bx, 21, 2u, fail_red, "FAILED");
            draw_centered_text(ui, 160, 58, 2u, fail_red, "MATCH FAILED");
            draw_centered_text(ui, 160, 88, 2u, bright, "PLAY LOUDER & RETRY");
            draw_centered_text(ui, 160, 118, 1u, muted_col, "CHECK GUITAR INPUT & OUTPUT");
        }
        return;
    }

    draw_config_frame(ui, accent, "GAIN MATCH", "KNOB:TURN/CLICK   HOLD KNOB/FSW:EXIT");
    const char *badge = nullptr;
    if (s->match_phase == MatchPhase::Done) badge = "DONE";
    else if (s->match_phase == MatchPhase::Failed) badge = "FAILED";
    if (badge) {
        const int32_t bx = 296 - static_cast<int32_t>(strlen(badge)) * 12;
        ui->text(ui->ctx, bx, 21, 2u,
                 s->match_phase == MatchPhase::Done ? rgb565(40, 224, 165) : rgb565(255, 80, 96),
                 badge);
    }

    draw_config_row_at(ui, accent, 43, 25, s->match_row == 0u, "MATCH B TO A", "ADJ B");
    draw_config_row_at(ui, accent, 71, 25, s->match_row == 1u, "MATCH A TO B", "ADJ A");
    draw_config_row_at(ui, accent, 99, 25, s->match_row == 2u, "MATCH TRIM",
                       s->match_trim_active ? "ON>CLR" : "CLEAR");

    if (s->match_trim_active) {
        ui->text(ui->ctx, 24, 132, 1u, rgb565(40, 224, 165), "LIVE TRIM ACTIVE (CLEAR TO RESET)");
    }
}

static void draw_preset_menu(const resona_ui *ui, const AppState *s, uint16_t accent)
{
    const unsigned page = s->preset_cursor / kConfigVisibleRows;
    const unsigned pages = (kNumPresets + kConfigVisibleRows - 1u) / kConfigVisibleRows;
    draw_config_frame(ui, accent, "PRESETS", "KNOB:LOAD  FSW:SAVE  HOLD KNOB:BACK", page, pages);

    const uint32_t first = page * kConfigVisibleRows;
    for (uint8_t i = 0u; i < kConfigVisibleRows && first + i < kNumPresets; ++i) {
        const uint32_t idx = first + i;
        const TonePreset &tp = s->presets.slots[idx];
        char name_buf[kPresetNameLen + 1u];
        if (tp.valid) {
            preset_name_cstr(tp, name_buf, sizeof(name_buf));
        } else {
            copy_label(name_buf, sizeof(name_buf), "(EMPTY)");
        }
        char label[24];
        const char mark = (tp.valid && idx == s->presets.active_preset) ? '*' : ' ';
        snprintf(label, sizeof(label), "%cP%02u %s", mark, (unsigned)(idx + 1u), name_buf);
        const char *val = tp.valid ? ((tp.active_ch & 1u) == 0u ? "CHA" : "CHB") : "---";
        draw_config_row(ui, accent, i, s->preset_cursor == idx, label, val);
    }
}

static const char *accent_choice_label(uint8_t id)
{
    if (id >= ACCENT_RED && id < ACCENT_CHOICE_COUNT) return kAccentPalette[id - 1u].name;
    return "AUTO";
}

static void draw_config_menu(const resona_ui *ui, const AppState *s, uint16_t accent)
{
    if (s->config_page == ConfigPage::Presets) {
        draw_preset_menu(ui, s, accent);
        return;
    }
    if (s->config_page == ConfigPage::Eq) {
        draw_eq_settings(ui, s, accent);
        return;
    }
    if (s->config_page == ConfigPage::Match) {
        draw_match_settings(ui, s, accent);
        return;
    }
    const unsigned page = s->menu_row / kConfigVisibleRows;
    const int first = (int)page * kConfigVisibleRows;
    const unsigned pages = (MENU_COUNT + kConfigVisibleRows - 1u) / kConfigVisibleRows;
    draw_config_frame(ui, accent, "SETTINGS", "KNOB:TURN/CLICK   HOLD KNOB/FSW:EXIT", page, pages);

    char preset_badge[8];
    snprintf(preset_badge, sizeof(preset_badge), "P%02u", (unsigned)(s->presets.active_preset & 0x0Fu) + 1u);

    const char *values[MENU_COUNT] = {
        preset_badge,
        (s->block_frames <= 64) ? "64 FRAMES" : (s->block_frames <= 128 ? "128 FRAMES" : "256 FRAMES"),
        s->store.config.bypass ? "BYPASS" : "MUTE",
        s->store.active_ch == 0 ? "A TO B" : "B TO A",
        s->config_post ? (s->store.config.eq_enabled ? "ON" : "OFF") : "N/A",
        s->config_post ? "EDIT" : "VIEW",
        s->config_post ? "OPEN" : "N/A",
        s->store.midi_thru ? "ON" : "OFF",
        accent_choice_label(s->store.ch_color[0]),
        accent_choice_label(s->store.ch_color[1]),
        "SAVE",
        "RETURN",
    };

    static const char *const kRowNames[MENU_COUNT] = {
        "PRESETS",
        "LATENCY",
        "CONFIG AUDIO",
        "COPY TONE",
        "GLOBAL EQ",
        "EQ SETTINGS",
        "AUTO GAIN MATCH",
        "MIDI THRU",
        "CH A COLOR",
        "CH B COLOR",
        "SAVE STATE",
        "CLOSE",
    };

    for (uint8_t i = 0u; i < kConfigVisibleRows && first + i < MENU_COUNT; ++i) {
        const int row = first + i;
        draw_config_row(ui, accent, i, s->menu_row == row, kRowNames[row], values[row]);
    }
}

static void draw_mute_overlay(const resona_ui *ui, const AppState *s, uint16_t accent)
{
    draw_box_frame(ui, 34, 38, 252, 96, rgb565(14, 17, 24), accent, 2);
    const char *title = "OUTPUT MUTED";
    const int32_t tw = text13_w(s, title);
    draw_text13(ui, s, 160 - tw / 2, 48, rgb565(255, 64, 85), title);

    const char *sub = "GUITAR OUTPUT PAUSED";
    const int32_t sw = text10_w(s, sub);
    draw_text10(ui, s, 160 - sw / 2, 68, rgb565(180, 190, 208), sub);

    // Live input activity bar so player can verify guitar signal while muted
    ui->rect(ui->ctx, 56, 88, 208, 14, rgb565(28, 34, 46));
    const int32_t fill = ((int32_t)s->in_level * 204) / 9;
    if (fill > 0) {
        ui->rect(ui->ctx, 58, 90, fill, 10, accent);
    }

    const char *hint = "FSW: PRESS TO UNMUTE / HOLD FOR CONFIG";
    const int32_t hw = text10_w(s, hint);
    draw_text10(ui, s, 160 - hw / 2, 112, accent, hint);
}

static void draw_channel_banner(const resona_ui *ui, const AppState *s, uint16_t banner_col)
{
    const uint8_t act_ch = s->store.active_ch & 1u;
    const ChannelParams &cp = s->store.ch[act_ch];
    const bool white_b = is_same_amp_ch_b(s);

    draw_box_frame(ui, 34, 38, 252, 96, rgb565(14, 17, 24), banner_col, 2);
    ui->rect(ui->ctx, 36, 40, 248, 4, banner_col);

    const char *ch_label = (act_ch == 0u) ? "CH A" : "CH B";
    draw_centered_text(ui, 160, 50, 4u, banner_col, ch_label);

    char amp_nm[20];
    if (cp.amp_enabled) {
        format_amp_label(s, cp.amp, amp_nm, sizeof(amp_nm));
    } else {
        copy_label(amp_nm, sizeof(amp_nm), "AMP OFF");
    }
    const int32_t aw = text13_w(s, amp_nm);
    draw_text13(ui, s, 160 - aw / 2, 90, cp.amp_enabled ? rgb565(240, 245, 252) : rgb565(255, 160, 60), amp_nm);

    const char *sub = white_b ? "SAME AMP - CH B" : (act_ch == 1u && is_same_amp_model(s) ? "SAME AMP (CUSTOM)" : "CHANNEL ACTIVE");
    const int32_t sw = text10_w(s, sub);
    draw_text10(ui, s, 160 - sw / 2, 112, white_b ? banner_col : rgb565(150, 162, 182), sub);
}

static void draw_main(AppState *s)
{
    uint16_t *px = nullptr;
    uint32_t stride = 0u;
    resona_ui *ui = P->screen_begin(&px, &stride);
    if (!ui) return;

    const uint8_t act_ch = s->store.active_ch & 1u;
    const ChannelParams &cp = s->store.ch[act_ch];
    const AccentColorInfo amp_info = resolve_channel_color_info(s, act_ch);
    const uint16_t accent = rgb565(amp_info.r, amp_info.g, amp_info.b);
    if (s->in_menu) {
        draw_config_menu(ui, s, accent);
        P->screen_present(0, 0, 0, 0);
        s->dirty = false;
        return;
    }

    const AccentColorInfo other_info = resolve_channel_color_info(s, act_ch ^ 1u);
    const uint16_t accent_dim = dim_rgb(amp_info.r, amp_info.g, amp_info.b, 55u);
    const uint16_t other_col = dim_rgb(other_info.r, other_info.g, other_info.b, 70u);

    // 1. Dark 4U-rack faceplate background & subtle neon trim
    ui->clear(ui->ctx, rgb565(12, 15, 20));
    draw_box_frame(ui, 1, 1, 318, 170, rgb565(17, 21, 29), dim_rgb(amp_info.r, amp_info.g, amp_info.b, 35u), 1);

    // 2. Left OUT / Right IN segmented meters (matches physical pedal jack layout)
    const bool clip_hold = (s->clip_until_ms > s->now_ms);
    draw_text10(ui, s, 3, 11, clip_hold ? rgb565(255, 64, 85) : rgb565(125, 138, 158), clip_hold ? "CLP" : "OUT");
    const int32_t in_w = text10_w(s, "IN");
    draw_text10(ui, s, 316 - in_w, 11, rgb565(125, 138, 158), "IN");
    draw_vertical_meter(ui, 5, s->out_level, clip_hold, accent, accent_dim);
    draw_vertical_meter(ui, 307, s->in_level, false, accent, accent_dim);

    // 3. Top Header: LITEAMP wordmark + [CH A | CH B] switch pill
    draw_text13(ui, s, 26, 5, rgb565(235, 240, 248), "LITEAMP");

    // 2ch pill at x=104..200
    draw_box_frame(ui, 102, 5, 102, 17, rgb565(22, 27, 37), rgb565(54, 64, 80), 1);
    if (act_ch == 0u) {
        ui->rect(ui->ctx, 103, 6, 50, 15, accent);
        draw_text10(ui, s, 114, 7, rgb565(12, 15, 20), "CH A");
        draw_text10(ui, s, 163, 7, other_col, "CH B");
    } else {
        ui->rect(ui->ctx, 153, 6, 50, 15, accent);
        draw_text10(ui, s, 114, 7, other_col, "CH A");
        draw_text10(ui, s, 163, 7, rgb565(12, 15, 20), "CH B");
    }

    if (s->key_locked) {
        const uint16_t lock_col = rgb565(255, 184, 60);
        const uint16_t lock_bg = rgb565(34, 26, 14);
        draw_box_frame(ui, 279, 5, 21, 17, lock_bg, lock_col, 1);
        draw_lock_icon(ui, 284, 7, lock_col, lock_bg);
    }

    // 4. AMP & Shared CAB selector boxes (y=26..52)
    const bool show_focus = !s->key_locked;
    const bool foc_amp = show_focus && (s->focus == FOC_AMP);
    const bool foc_cab = show_focus && (s->focus == FOC_CAB);
    draw_box_frame(ui, 20, 26, 138, 25,
                   foc_amp ? rgb565(28, 35, 48) : rgb565(22, 27, 37),
                   foc_amp ? accent : rgb565(52, 62, 78), foc_amp ? 2 : 1);
    draw_text10(ui, s, 26, 32, foc_amp ? accent : rgb565(128, 140, 160), "AMP");
    char amp_nm[20];
    if (cp.amp_enabled) {
        format_amp_label(s, cp.amp, amp_nm, sizeof(amp_nm));
    } else {
        copy_label(amp_nm, sizeof(amp_nm), "OFF");
    }
    const uint16_t amp_col = cp.amp_enabled ? rgb565(240, 245, 252) : rgb565(255, 160, 60);
    if (text13_w(s, amp_nm) <= 100) {
        draw_text13(ui, s, 54, 30, amp_col, amp_nm);
    } else {
        draw_text10(ui, s, 54, 32, amp_col, amp_nm);
    }

    draw_box_frame(ui, 164, 26, 136, 25,
                   foc_cab ? rgb565(28, 35, 48) : rgb565(22, 27, 37),
                   foc_cab ? accent : rgb565(52, 62, 78), foc_cab ? 2 : 1);
    draw_text10(ui, s, 170, 32, foc_cab ? accent : rgb565(128, 140, 160), "CAB");
    char cab_nm[20];
    if (s->store.cab_enabled) {
        format_cab_label(s, s->store.cab_slot, cab_nm, sizeof(cab_nm));
    } else {
        copy_label(cab_nm, sizeof(cab_nm), "OFF");
    }
    const uint16_t cab_col = s->store.cab_enabled ? rgb565(240, 245, 252) : rgb565(255, 160, 60);
    if (text13_w(s, cab_nm) <= 92) {
        draw_text13(ui, s, 204, 30, cab_col, cab_nm);
    } else {
        draw_text10(ui, s, 204, 32, cab_col, cab_nm);
    }

    // 5. Five knobs in a row: GATE, INPUT, OUTPUT, COLOR, DELAY
    char v_gate[16], v_in[16], v_out[16], v_col[16], v_dly[16];
    if (cp.gate_tenths <= 0) {
        P->format(v_gate, sizeof(v_gate), "OFF");
    } else {
        const int thr_tenths = -800 + (int)cp.gate_tenths;
        const int g_abs = thr_tenths < 0 ? -thr_tenths : thr_tenths;
        if (g_abs % 10 == 0) {
            P->format(v_gate, sizeof(v_gate), "%d dB", thr_tenths / 10);
        } else {
            P->format(v_gate, sizeof(v_gate), "%s%d.%d", thr_tenths < 0 ? "-" : "", g_abs / 10, g_abs % 10);
        }
    }

    const int in_tenths = (int)cp.input_tenths;
    const int in_abs = in_tenths < 0 ? -in_tenths : in_tenths;
    P->format(v_in, sizeof(v_in), "%s%d.%d", in_tenths < 0 ? "-" : (in_tenths > 0 ? "+" : ""), in_abs / 10, in_abs % 10);

    format_output_db(v_out, sizeof(v_out), cp.out_permille, false);

    if (cp.color_pct == 0) {
        P->format(v_col, sizeof(v_col), "OFF");
    } else {
        P->format(v_col, sizeof(v_col), "%+d%%", (int)cp.color_pct);
    }

    if (cp.delay_pct == 0u) {
        P->format(v_dly, sizeof(v_dly), "OFF");
    } else {
        P->format(v_dly, sizeof(v_dly), "%u%%", (unsigned)cp.delay_pct);
    }

    static const int32_t kKnobX[5] = {46, 103, 160, 217, 274};
    const int32_t ky = 84;

    draw_knob_dial(ui, s, kKnobX[0], ky, (float)cp.gate_tenths / 800.0f,
                   show_focus && s->focus == FOC_GATE, false, "GATE", v_gate, accent, accent_dim);
    draw_knob_dial(ui, s, kKnobX[1], ky, (float)(cp.input_tenths + 240) / 360.0f,
                   show_focus && s->focus == FOC_INPUT, true, "INPUT", v_in, accent, accent_dim);
    draw_knob_dial(ui, s, kKnobX[2], ky, (float)cp.out_permille / 1000.0f,
                   show_focus && s->focus == FOC_OUTPUT, false, "OUTPUT", v_out, accent, accent_dim);
    draw_knob_dial(ui, s, kKnobX[3], ky, (float)(cp.color_pct + 100) / 200.0f,
                   show_focus && s->focus == FOC_COLOR, true, "COLOR", v_col, accent, accent_dim);
    draw_knob_dial(ui, s, kKnobX[4], ky, (float)cp.delay_pct / 100.0f,
                   show_focus && s->focus == FOC_DELAY, false, "DELAY", v_dly, accent, accent_dim);

    // 6. Bottom status bar (y=151..169)
    ui->rect(ui->ctx, 18, 150, 284, 1, rgb565(38, 46, 58));

    // Fixed-red GATE CLOSED indicator (dark when open, fixed #FF4055 red when closed)
    // Approximate gate closure from input meter & active gate threshold
    const bool gate_closed = (cp.gate_tenths > 0) && ((int)s->in_level * 90 < (int)cp.gate_tenths);
    const uint16_t gate_col = gate_closed ? rgb565(255, 64, 85) : rgb565(39, 45, 54);
    ui->rect(ui->ctx, 20, 156, 6, 6, gate_col);
    draw_text10(ui, s, 29, 153, gate_closed ? rgb565(255, 110, 125) : rgb565(105, 116, 134), "GATE");

    // Center toast or control hint
    if (s->toast_until_ms > s->now_ms && s->toast[0]) {
        const int32_t tw = text10_w(s, s->toast);
        const uint16_t tbg = s->toast_warn ? rgb565(255, 184, 60) : accent;
        ui->rect(ui->ctx, 156 - tw / 2 - 6, 152, tw + 12, 15, tbg);
        draw_text10(ui, s, 156 - tw / 2, 153, rgb565(12, 15, 20), s->toast);
    } else if (!s->graph_ready && s->graph_begun) {
        draw_text10(ui, s, 72, 153, rgb565(255, 170, 60), "SIMULATOR / PACK PREVIEW");
    } else if (s->key_locked) {
        const char *mode_tag = s->shared_pre ? "2CH:SHARED" : (s->h_standby_nam ? "2 NAM" : "1 NAM");
        draw_text10(ui, s, 68, 153, rgb565(255, 192, 92), "HOLD KNOB:UNLOCK FSW:A/B");
        const int32_t mw = text10_w(s, mode_tag);
        draw_text10(ui, s, 298 - mw, 153, accent_dim, mode_tag);
    } else {
        const char *mode_tag = s->shared_pre ? "2CH:SHARED" : (s->h_standby_nam ? "2 NAM" : "1 NAM");
        draw_text10(ui, s, 68, 153, rgb565(118, 130, 148), "KNOB:SEL FSW:A/B HOLD:CFG");
        const int32_t mw = text10_w(s, mode_tag);
        draw_text10(ui, s, 298 - mw, 153, accent_dim, mode_tag);
    }

    if (s->muted) {
        draw_mute_overlay(ui, s, accent);
    } else if (s->ch_banner_until_ms > s->now_ms) {
        draw_channel_banner(ui, s, accent);
    }

    P->screen_present(0, 0, 0, 0);
    s->dirty = false;
}

// ---- App lifecycle & input --------------------------------------------------

static void handle_eq_input(AppState *s, const resona_event &in, uint32_t now_ms = 0u)
{
    const bool selector = in.input == RESONA_INPUT_SELECTOR;
    const bool customize = in.input == RESONA_INPUT_CUSTOMIZE;
    if (!selector && !customize) return;
    if (in.kind == RESONA_EVENT_LONG) {
        if (selector) set_config_page(s, ConfigPage::Menu);
        else close_config(s);
        return;
    }
    if (selector && in.kind == RESONA_EVENT_TURN) {
        int next = ((int)s->eq_row + in.value) % kEqFieldCount;
        if (next < 0) next += kEqFieldCount;
        s->eq_row = (uint8_t)next;
        s->dirty = true;
        return;
    }
    if (customize && in.kind == RESONA_EVENT_CLICK) {
        toggle_eq(s);
        return;
    }
    const bool adjust = customize && in.kind == RESONA_EVENT_TURN && in.value != 0;
    if (!s->config_post || (!adjust && in.kind != RESONA_EVENT_DOUBLE)) return;

    const EqSelection selected = eq_selection(s->eq_row);
    const uint8_t field = kEqBands[selected.band].first_field + selected.dial;
    const EqField &spec = kEqFields[field];
    int16_t &value = s->store.config.eq[field];
    int next = spec.def;
    if (adjust) {
        const uint8_t tier = enc2_accel_tier(s, in.value, now_ms, (uint8_t)(0x80u | s->eq_row));
        const int dir = in.value > 0 ? 1 : -1;
        int step = 1;
        if (spec.unit == EqField::Hz) {
            static constexpr int kDiv[4] = {32, 16, 8, 4};
            static constexpr int kMin[4] = {1, 2, 5, 10};
            static constexpr int kMax[4] = {500, 1000, 1500, 2000};
            step = clampi(value / kDiv[tier], kMin[tier], kMax[tier]);
        } else if (spec.unit == EqField::Db) {
            static constexpr int kDbSteps[4] = {1, 2, 4, 6};
            step = kDbSteps[tier];
        } else {
            static constexpr int kQSteps[4] = {1, 2, 5, 10};
            step = kQSteps[tier];
        }
        next = clampi(value + dir * step, spec.min, spec.max);
    }
    if (next != value && push_eq_field(s, field, next) == RESONA_OK) {
        value = (int16_t)next;
        send_midi_cc(s, (uint8_t)(51u + field), encode_eq_field_cc(field, next));
        mark_dirty(s);
    }
}

static void handle_menu_input(AppState *s, const resona_event &in, uint32_t now_ms = 0u)
{
    if (s->config_page == ConfigPage::Presets) {
        const bool selector = in.input == RESONA_INPUT_SELECTOR;
        const bool customize = in.input == RESONA_INPUT_CUSTOMIZE;
        if (!selector && !customize) return;
        if (in.kind == RESONA_EVENT_LONG) {
            if (selector) set_config_page(s, ConfigPage::Menu);
            else close_config(s);
            return;
        }
        if (selector && in.kind == RESONA_EVENT_TURN) {
            int next = ((int)s->preset_cursor + in.value) % (int)kNumPresets;
            if (next < 0) next += (int)kNumPresets;
            s->preset_cursor = (uint8_t)next;
            s->dirty = true;
        } else if (selector && in.kind == RESONA_EVENT_CLICK) {
            if (load_preset(s, s->preset_cursor)) {
                char msg[24];
                snprintf(msg, sizeof(msg), "LOADED P%02u", (unsigned)s->preset_cursor + 1u);
                close_config(s);
                set_toast(s, msg);
            }
        } else if (customize && in.kind == RESONA_EVENT_CLICK) {
            save_preset(s, s->preset_cursor, nullptr, 0u);
            char msg[24];
            snprintf(msg, sizeof(msg), "SAVED P%02u", (unsigned)s->preset_cursor + 1u);
            close_config(s);
            set_toast(s, msg);
        }
        return;
    }
    if (s->config_page == ConfigPage::Eq) {
        handle_eq_input(s, in, now_ms);
        return;
    }
    if (in.kind == RESONA_EVENT_LONG && (in.input == RESONA_INPUT_SELECTOR || in.input == RESONA_INPUT_CUSTOMIZE)) {
        close_config(s);
        return;
    }
    if (s->config_page == ConfigPage::Match) {
        if (matching(s)) return;
        if (s->match_result_view) {
            if (in.kind != RESONA_EVENT_CLICK) return;
            if (in.input == RESONA_INPUT_CUSTOMIZE &&
                s->match_phase == MatchPhase::Done && s->match_rec_valid) {
                const uint8_t tch = s->match_rec_ch & 1u;
                char rec_val[16];
                format_output_db(rec_val, sizeof(rec_val), s->match_rec_permille, false);
                char toast_msg[28];
                snprintf(toast_msg, sizeof(toast_msg), "SET CH %c OUT %sdB", tch == 1u ? 'B' : 'A', rec_val);
                clear_match_state(s);
                close_config(s);
                switch_channel(s, tch);
                s->focus = FOC_OUTPUT;
                set_toast(s, toast_msg, 4500u);
                mark_dirty(s);
            } else if (in.input == RESONA_INPUT_SELECTOR || in.input == RESONA_INPUT_CUSTOMIZE) {
                s->match_result_view = false;
                s->dirty = true;
            }
            return;
        }
        if (in.input != RESONA_INPUT_SELECTOR) return;
        if (in.kind == RESONA_EVENT_TURN) {
            int next = ((int)s->match_row + in.value) % 3;
            if (next < 0) next += 3;
            s->match_row = (uint8_t)next;
            s->dirty = true;
        } else if (in.kind == RESONA_EVENT_CLICK) {
            if (s->match_row == 2u) {
                clear_match_state(s);
            } else {
                start_match(s, s->match_row == 0u ? 1u : 0u);
            }
        }
        return;
    }
    if (in.input != RESONA_INPUT_SELECTOR) return;
    if (in.kind == RESONA_EVENT_TURN) {
        int next = ((int)s->menu_row + in.value) % (int)MENU_COUNT;
        if (next < 0) next += (int)MENU_COUNT;
        s->menu_row = (uint8_t)next;
        s->dirty = true;
        return;
    }
    if (in.kind != RESONA_EVENT_CLICK) return;

    switch (s->menu_row) {
    case MENU_PRESETS:
        s->preset_cursor = s->presets.active_preset & 0x0Fu;
        set_config_page(s, ConfigPage::Presets);
        break;
    case MENU_LATENCY: {
        const int32_t next_bf = (s->block_frames <= 64) ? 128 : (s->block_frames <= 128 ? 256 : 64);
        if (P->setting_set && P->setting_set(RESONA_SETTING_BLOCK_FRAMES, next_bf) == RESONA_OK) {
            s->block_frames = next_bf;
            send_midi_cc(s, 98u, encode_bf_idx(next_bf));
            mark_dirty(s);
        }
        break;
    }
    case MENU_AUDIO:
        set_config_audio(s, true, !s->store.config.bypass);
        break;
    case MENU_EQ_ENABLE:
        toggle_eq(s);
        break;
    case MENU_EQ_EDIT:
        s->eq_row = 0u;
        set_config_page(s, ConfigPage::Eq);
        break;
    case MENU_GAIN_MATCH:
        if (s->config_post) {
            s->match_phase = MatchPhase::Ready;
            s->match_row = 0u;
            s->match_result_view = false;
            set_config_page(s, ConfigPage::Match);
        }
        break;
    case MENU_MIDI_THRU:
        s->store.midi_thru = s->store.midi_thru ? 0u : 1u;
        send_midi_cc(s, 19u, s->store.midi_thru ? 127u : 0u);
        mark_dirty(s);
        break;
    case MENU_CH_A_COLOR:
    case MENU_CH_B_COLOR: {
        const uint8_t ch = (s->menu_row == MENU_CH_A_COLOR) ? 0u : 1u;
        s->store.ch_color[ch] = (uint8_t)((s->store.ch_color[ch] + 1u) % ACCENT_CHOICE_COUNT);
        update_physical_led(s);
        send_midi_cc(s, (uint8_t)(28u + ch), s->store.ch_color[ch]);
        mark_dirty(s);
        break;
    }
    case MENU_COPY_CH: {
        const uint8_t src = s->store.active_ch & 1u;
        s->store.ch[src ^ 1u] = s->store.ch[src];
        rebuild_audio_engine(s, false);
        update_physical_led(s);
        close_config(s);
        set_toast(s, src == 0 ? "COPIED A -> B" : "COPIED B -> A");
        send_midi_cc(s, 15u, src == 0u ? 0u : 127u);
        mark_dirty(s);
        break;
    }
    case MENU_SAVE:
        save_store(s);
        close_config(s);
        set_toast(s, "SETTINGS SAVED");
        send_midi_cc(s, 14u, 127u);
        mark_dirty(s);
        break;
    case MENU_BACK:
        close_config(s);
        break;
    }
    s->dirty = true;
}

static int init(void *state, const resona_platform *platform)
{
    AppState *s = static_cast<AppState *>(state);
    P = platform;
    if (!P || P->version != RESONA_PLATFORM_VERSION || P->size < sizeof(resona_platform)) {
        return -1;
    }

    s->font13_ok = resona_font_valid(&kFontChakra13) != 0;
    s->font10_ok = resona_font_valid(&kFontChakra10) != 0;

    if (!P->app_store_read || P->app_store_read(0u, &s->store, offsetof(PersistentStore, config)) != RESONA_OK) {
        set_defaults(s->store);
        s->store.config = {};
    } else {
        constexpr uint32_t config_offset = offsetof(PersistentStore, config);
        if (P->app_store_read(config_offset, &s->store.config, sizeof(s->store.config)) != RESONA_OK) {
            s->store.config = {};
        }
    }
    validate_store(s->store);

    if (!P->app_store_read || P->app_store_read(kPresetBankOffset, &s->presets, sizeof(s->presets)) != RESONA_OK) {
        s->presets = {};
    }
    validate_presets(s->presets, s->store);
    s->preset_cursor = s->presets.active_preset & 0x0Fu;
    s->ch_banner_until_ms = 0u;

    s->focus = FOC_INPUT;
    s->in_menu = false;
    s->menu_row = 0u;
    s->muted = false;
    s->block_frames = 64;
    s->midi_channel = 0;
    s->midi_sync_ports = 0u;
    s->midi_state_dirty = false;
    s->midi_presets_dirty = false;
    s->midi_meter_dirty = false;
    s->last_midi_push_ms = 0u;
    s->last_meter_push_ms = 0u;
    s->midi_tx_exclude_port = kMidiPortNone;
    s->switch_suppress_cc = false;
    if (P->setting_get) {
        int32_t bf = 64;
        if (P->setting_get(RESONA_SETTING_BLOCK_FRAMES, &bf) == 0 && (bf == 64 || bf == 128 || bf == 256)) {
            s->block_frames = bf;
        }
        int32_t mc = 0;
        if (P->setting_get(RESONA_SETTING_MIDI_CHANNEL, &mc) == 0 && mc >= 0 && mc <= 16) {
            s->midi_channel = mc;
        }
    }

    if (P->input_config) {
        // Enable double-click on Enc1 for quick Save. Enc2 distinguishes A/B from Config.
        P->input_config(RESONA_INPUT_SELECTOR, RESONA_INPUT_DOUBLE);
        P->input_config(RESONA_INPUT_CUSTOMIZE, 0u);
    }

    s->loaded_amp = 0xFFu;
    s->loaded_cab = 0xFFu;
    s->standby_amp = 0xFFu;
    s->refused_standby_amp = 0xFFu;

    scan_assets(s);
    rebuild_audio_engine(s, false);
    update_physical_led(s);

    if (P->timer_start) {
        P->timer_start(kTimerPoll, 50u, 0u);  // 20 Hz meter & health poll
    }

    s->dirty = true;
    P->log("LiteAmp Box: ready");
    return 0;
}

static void push_eq_value(AppState *s, uint8_t field, int value)
{
    const EqField &spec = kEqFields[field];
    const int clamped = clampi(value, spec.min, spec.max);
    if (s->config_post) {
        if (push_eq_field(s, field, clamped) != RESONA_OK) return;
    }
    s->store.config.eq[field] = (int16_t)clamped;
    send_midi_cc(s, (uint8_t)(51u + field), encode_eq_field_cc(field, clamped));
    mark_dirty(s);
}

static void apply_channel_param(AppState *s, uint8_t ch, uint8_t param_idx, int value)
{
    ch &= 1u;
    ChannelParams &cp = s->store.ch[ch];
    switch (param_idx) {
    case 0u: {  // Amp slot 0..29 (ON), or 30 (OFF while keeping slot)
        if (value >= (int)kMaxModelSlots) {
            cp.amp_enabled = 0u;
        } else {
            cp.amp = (uint8_t)clampi(value, 0, (int)kMaxModelSlots - 1);
            cp.amp_enabled = 1u;
        }
        if (ch == (s->store.active_ch & 1u)) {
            rebuild_audio_engine(s, false);
        }
        update_physical_led(s);
        send_midi_cc(s, (uint8_t)(ch == 0u ? 36u : 46u), cp.amp_enabled ? 127u : 0u);
        break;
    }
    case 1u:  // Gate tenths 0..800
        cp.gate_tenths = (int16_t)clampi(value, 0, 800);
        push_pre_params(s, ch);
        break;
    case 2u:  // Input tenths-dB -240..120
        cp.input_tenths = (int16_t)clampi(value, -240, 120);
        push_pre_params(s, ch);
        break;
    case 3u:  // Out permille 0..1000
        cp.out_permille = (uint16_t)clampi(value, 0, 1000);
        if (ch == (s->store.active_ch & 1u)) push_post_channel_params(s);
        break;
    case 4u:  // Color pct -100..100
        cp.color_pct = (int8_t)clampi(value, -100, 100);
        if (ch == (s->store.active_ch & 1u)) push_post_channel_params(s);
        break;
    case 5u:  // Delay pct 0..100
        cp.delay_pct = (uint8_t)clampi(value, 0, 100);
        if (ch == (s->store.active_ch & 1u)) push_post_channel_params(s);
        break;
    default:
        return;
    }
    send_midi_cc(s, (uint8_t)((ch == 0u ? 30u : 40u) + param_idx), encode_ch_param_cc(cp, param_idx));
    mark_dirty(s);
}

static void apply_global_setting(AppState *s, uint32_t setting_id, int32_t value)
{
    if (!P || !P->setting_set) return;
    int32_t v = value;
    switch (setting_id) {
    case RESONA_SETTING_VOLUME:
    case RESONA_SETTING_USB_VOLUME:
    case RESONA_SETTING_BT_VOLUME:
        v = clampi(value, 0, 100);
        break;
    case RESONA_SETTING_BYPASS:
    case RESONA_SETTING_LOOPBACK:
    case RESONA_SETTING_BT_ENABLE:
        v = value ? 1 : 0;
        break;
    case RESONA_SETTING_INPUT_GAIN:
        v = clampi(value, -20, 20);
        break;
    case RESONA_SETTING_MIDI_CHANNEL:
        v = (value >= 0 && value <= 16) ? value : 0;
        break;
    case RESONA_SETTING_BLOCK_FRAMES:
        v = (value <= 64) ? 64 : (value <= 128 ? 128 : 256);
        break;
    default:
        return;
    }
    if (P->setting_set(setting_id, v) == RESONA_OK) {
        if (setting_id == RESONA_SETTING_MIDI_CHANNEL) s->midi_channel = v;
        if (setting_id == RESONA_SETTING_BLOCK_FRAMES) s->block_frames = v;
        mark_dirty(s);
    }
}

static void apply_ch_cc(AppState *s, uint8_t ch, uint8_t sub_idx, uint8_t val)
{
    int mapped = 0;
    switch (sub_idx) {
    case 0u:
        mapped = (val < kMaxModelSlots) ? (int)val : (int)kModelOff;
        break;
    case 1u:
        mapped = (val == 0u) ? 0 : (((int)val * 800 + 63) / 127);
        break;
    case 2u:
        mapped = (val == 85u) ? 0 : (((int)val * 360 + 63) / 127 - 240);
        break;
    case 3u:
        mapped = (val == 102u) ? 800 : (((int)val * 1000 + 63) / 127);
        break;
    case 4u:
        mapped = (val == 64u) ? 0 : (((int)val * 200 + 63) / 127 - 100);
        break;
    case 5u:
        mapped = ((int)val * 100 + 63) / 127;
        break;
    default:
        return;
    }
    apply_channel_param(s, ch, sub_idx, mapped);
}

static void apply_eq_cc(AppState *s, uint8_t field, uint8_t val)
{
    if (field >= kEqFieldCount) return;
    const EqField &spec = kEqFields[field];
    int mapped = spec.def;
    if (spec.unit == EqField::Hz) {
        const float ratio = (float)spec.max / (float)spec.min;
        const float hz = (float)spec.min * resona_powf(ratio, (float)val / 127.0f);
        mapped = (int)(hz + 0.5f);
    } else if (spec.unit == EqField::Db) {
        mapped = (val == 64u) ? 0 : (((int)val * 48 + 63) / 127 - 24);
    } else {
        mapped = 3 + ((int)val * 77 + 63) / 127;
    }
    push_eq_value(s, field, mapped);
}

static void handle_sysex(AppState *s, uint32_t port, const uint8_t *data, uint32_t len)
{
    // LiteAmp カスタム SysEx: F0 7D 4C 41 <cmd> [payload...] F7
    if (len < 6u || data[0] != 0xF0u || data[len - 1u] != 0xF7u) return;
    if (data[1] != 0x7Du || data[2] != 0x4Cu || data[3] != 0x41u) return;

    const uint8_t cmd = data[4];
    const uint8_t *pl = &data[5];
    const uint32_t plen = len - 6u;

    s->midi_sync_ports |= (uint8_t)(1u << (port & 7u));
    ScopedMidiExclude exclude_src(s, port);

    switch (cmd) {
    case 0x01u:  // GET_STATE
        send_state_sysex(s, port);
        break;

    case 0x02u:  // Legacy SET_SLOT_MAP (deprecated; direct 30-slot selection is active)
        send_state_sysex(s, port);
        break;

    case 0x03u: {  // SET_EXACT_PARAM: [target_id, lo7, hi7] (14-bit signed value)
        if (plen < 3u) break;
        const uint8_t id = pl[0];
        const uint16_t raw14 = (uint16_t)(pl[1] & 0x7Fu) | (uint16_t)((pl[2] & 0x7Fu) << 7);
        const int16_t val = (raw14 & 0x2000u) ? (int16_t)(raw14 | 0xC000u) : (int16_t)raw14;
        if (id < 6u) {
            apply_channel_param(s, 0u, id, val);
        } else if (id < 12u) {
            apply_channel_param(s, 1u, (uint8_t)(id - 6u), val);
        } else if (id == 12u) {
            if (val >= (int)kMaxModelSlots) {
                s->store.cab_enabled = 0u;
            } else if (val >= 0) {
                s->store.cab_slot = (uint8_t)val;
                s->store.cab_enabled = 1u;
            }
            rebuild_audio_engine(s, false);
            send_midi_cc(s, 27u, s->store.cab_enabled ? 127u : 0u);
            send_midi_cc(s, 11u, s->store.cab_enabled ? s->store.cab_slot : (uint8_t)kModelOff);
            mark_dirty(s);
        } else if (id == 13u) {
            if (!matching(s)) switch_channel(s, val ? 1u : 0u);
        } else if (id == 14u) {
            if ((val != 0) != s->muted) toggle_mute(s);
        } else if (id == 15u) {
            set_config_audio(s, s->in_menu, val != 0);
        } else if (id == 16u) {
            if ((val != 0) != (s->store.config.eq_enabled != 0)) toggle_eq(s);
        } else if (id >= 17u && id < 17u + kEqFieldCount) {
            push_eq_value(s, (uint8_t)(id - 17u), val);
        } else if (id >= 27u && id <= 35u) {
            apply_global_setting(s, (uint32_t)(id - 27u + 1u), (int32_t)val);
        } else if (id == 36u) {
            const uint8_t next = val ? 1u : 0u;
            if (s->store.midi_thru != next) {
                s->store.midi_thru = next;
                send_midi_cc(s, 19u, next ? 127u : 0u);
                mark_dirty(s);
            }
        } else if (id == 37u || id == 38u) {
            const uint8_t ch = (id == 37u) ? 0u : 1u;
            const uint8_t next = val ? 1u : 0u;
            s->store.ch[ch].amp_enabled = next;
            if (ch == (s->store.active_ch & 1u)) rebuild_audio_engine(s, false);
            update_physical_led(s);
            send_midi_cc(s, (uint8_t)(ch == 0u ? 36u : 46u), next ? 127u : 0u);
            send_midi_cc(s, (uint8_t)(ch == 0u ? 30u : 40u), encode_ch_param_cc(s->store.ch[ch], 0u));
            mark_dirty(s);
        } else if (id == 39u) {
            s->store.cab_enabled = val ? 1u : 0u;
            rebuild_audio_engine(s, false);
            send_midi_cc(s, 27u, s->store.cab_enabled ? 127u : 0u);
            send_midi_cc(s, 11u, s->store.cab_enabled ? s->store.cab_slot : (uint8_t)kModelOff);
            mark_dirty(s);
        } else if (id == 40u || id == 41u) {
            const uint8_t ch = (id == 40u) ? 0u : 1u;
            const uint8_t next = (uint8_t)clampi(val, 0, (int)ACCENT_CHOICE_COUNT - 1);
            s->store.ch_color[ch] = next;
            update_physical_led(s);
            send_midi_cc(s, (uint8_t)(28u + ch), next);
            mark_dirty(s);
        }
        break;
    }

    case 0x04u: {  // SET_GLOBAL_EQ: pack7([enabled, b0..b4(+30), level(+24), persist])
        uint8_t raw[8];
        if (plen < 8u || !P->global_eq_set) break;
        const size_t n = unpack7_decode(pl, plen, raw, sizeof(raw));
        if (n < 8u) break;
        const uint32_t en = raw[0] ? 1u : 0u;
        int8_t bands[5];
        for (int i = 0; i < 5; ++i) bands[i] = (int8_t)clampi((int)raw[1 + i] - 30, -30, 30);
        const int8_t lvl = (int8_t)clampi((int)raw[6] - 24, -24, 24);
        const uint32_t persist = raw[7] ? 1u : 0u;
        if (resona_global_eq_valid(en, bands, lvl, persist)) {
            P->global_eq_set(en, bands, lvl, persist);
            mark_dirty(s);
        }
        send_state_sysex(s, port);
        break;
    }

    case 0x05u:  // RESCAN_MODELS
        scan_assets(s);
        rebuild_audio_engine(s, true);
        update_physical_led(s);
        mark_dirty(s);
        send_state_sysex(s, port);
        break;

    case 0x06u:  // GET_PRESETS
        send_preset_list_sysex(s, port);
        break;

    case 0x07u: {  // SAVE_PRESET_NAMED: [idx(0..15), ascii...]
        if (plen < 1u) break;
        const uint8_t idx = pl[0] & 0x0Fu;
        const char *nm = (plen > 1u) ? reinterpret_cast<const char *>(&pl[1]) : nullptr;
        const size_t nm_len = (plen > 1u) ? (size_t)(plen - 1u) : 0u;
        save_preset(s, idx, nm, nm_len);
        set_toast(s, "PRESET SAVED");
        send_state_sysex(s, port);
        send_preset_list_sysex(s, port);
        break;
    }

    case 0x08u: {  // LOAD_PRESET: [idx(0..15)]
        if (plen < 1u) break;
        if (load_preset(s, pl[0] & 0x0Fu)) {
            set_toast(s, "PRESET LOADED");
        }
        send_state_sysex(s, port);
        send_preset_list_sysex(s, port);
        break;
    }

    case 0x09u: {  // DELETE_PRESET: [idx(0..15)]
        if (plen < 1u) break;
        delete_preset(s, pl[0] & 0x0Fu);
        send_preset_list_sysex(s, port);
        break;
    }

    case 0x0Au: {  // SET_NAM_COLOR: [slot(0..29 | 0x7F=reset_all), color(0..4)]
        if (plen < 1u) break;
        if (pl[0] == 0x7Fu) {
            for (uint32_t i = 0u; i < kMaxModelSlots; ++i) s->store.nam_color[i] = kDefaultSlotColors[i];
            save_store(s);
            update_physical_led(s);
            mark_dirty(s);
        } else if (plen >= 2u && pl[0] < kMaxModelSlots && pl[1] < kAccentCount) {
            s->store.nam_color[pl[0]] = pl[1];
            save_store(s);
            update_physical_led(s);
            mark_dirty(s);
        }
        send_state_sysex(s, port);
        break;
    }

    default:
        break;
    }
}

static void handle_midi_event(AppState *s, const resona_app_event *ev)
{
    const uint8_t *data = ev->u.midi.data;
    const uint32_t len = ev->u.midi.len;
    const uint32_t port = ev->u.midi.port;
    if (!data || len == 0u) return;

    if (data[0] == 0xF0u) {
        handle_sysex(s, port, data, len);
        return;
    }

    // MIDI Thru (非 SysEx メッセージをチャンネルフィルタ前に他ポートへ転送、送信元ポートには返さない)
    if (s->store.midi_thru && P && P->midi_send) {
        for (uint32_t dst : kMidiPorts) {
            if (dst != port) P->midi_send(dst, data, len);
        }
    }

    if (len < 2u) return;

    // システム設定の MIDI チャンネルでフィルタ（0 = OMNI）
    if (s->midi_channel >= 1 && s->midi_channel <= 16) {
        const uint8_t msg_ch = (uint8_t)(data[0] & 0x0Fu);
        if (msg_ch != (uint8_t)(s->midi_channel - 1)) return;
    }

    // 標準 MIDI 入力由来の変更では合成 CC 再送を抑止する（SysEx 同期と Thru に任せる）
    ScopedMidiExclude suppress_cc(s, kMidiSuppressCc);

    const uint8_t status = data[0] & 0xF0u;
    const uint8_t d1 = data[1];
    const uint8_t d2 = len >= 3u ? data[2] : 0u;

    if (status == 0xC0u) {
        if (d1 <= 1u) {
            if (!matching(s)) switch_channel(s, d1);
        } else if (d1 >= 2u && d1 <= 31u) {
            apply_channel_param(s, s->store.active_ch, 0u, (int)(d1 - 2u));
        } else if (d1 == 32u) {
            apply_channel_param(s, s->store.active_ch, 0u, (int)kModelOff);
        }
        return;
    }
    if (status != 0xB0u || len < 3u) return;

    if (d1 == 10u || d1 == 64u || d1 == 80u) {
        if (!matching(s)) switch_channel(s, d2 >= 64u ? 1u : 0u);
    } else if (d1 == 11u) {
        if (d2 >= kMaxModelSlots) {
            s->store.cab_enabled = 0u;
        } else {
            s->store.cab_slot = d2;
            s->store.cab_enabled = 1u;
        }
        rebuild_audio_engine(s, false);
        mark_dirty(s);
    } else if (d1 == 12u) {
        if ((d2 >= 64u) != s->muted) toggle_mute(s);
    } else if (d1 == 13u) {
        set_config_audio(s, s->in_menu, d2 >= 64u);
    } else if (d1 == 14u && d2 >= 64u) {
        save_store(s);
        set_toast(s, "SAVED CH A + B");
        mark_dirty(s);
    } else if (d1 == 19u) {
        const uint8_t next = (d2 >= 64u) ? 1u : 0u;
        if (s->store.midi_thru != next) {
            s->store.midi_thru = next;
            mark_dirty(s);
        }
    } else if (d1 == 26u) {
        const uint8_t act = s->store.active_ch & 1u;
        s->store.ch[act].amp_enabled = (d2 >= 64u) ? 1u : 0u;
        rebuild_audio_engine(s, false);
        update_physical_led(s);
        mark_dirty(s);
    } else if (d1 == 27u) {
        s->store.cab_enabled = (d2 >= 64u) ? 1u : 0u;
        rebuild_audio_engine(s, false);
        mark_dirty(s);
    } else if (d1 == 28u || d1 == 29u) {
        const uint8_t ch = (uint8_t)(d1 - 28u);
        s->store.ch_color[ch] = (d2 < ACCENT_CHOICE_COUNT) ? d2 : ACCENT_AUTO;
        update_physical_led(s);
        mark_dirty(s);
    } else if (d1 == 36u || d1 == 46u) {
        const uint8_t ch = (d1 == 36u) ? 0u : 1u;
        s->store.ch[ch].amp_enabled = (d2 >= 64u) ? 1u : 0u;
        if (ch == (s->store.active_ch & 1u)) rebuild_audio_engine(s, false);
        update_physical_led(s);
        mark_dirty(s);
    } else if (d1 == 15u) {
        const uint8_t src = (d2 < 64u) ? 0u : 1u;
        s->store.ch[src ^ 1u] = s->store.ch[src];
        rebuild_audio_engine(s, false);
        update_physical_led(s);
        mark_dirty(s);
        set_toast(s, src == 0u ? "COPIED A -> B" : "COPIED B -> A");
    } else if (d1 == 16u) {
        if (d2 == 0u && matching(s)) {
            stop_match(s, false);
        } else if (d2 == 1u && !matching(s) && s->config_post) {
            clear_match_state(s);
        } else if ((d2 == 2u || (d2 >= 64u && d2 <= 95u)) && !matching(s)) {
            start_match(s, 1u);  // A 基準で B を調整
        } else if ((d2 == 3u || d2 >= 96u) && !matching(s)) {
            start_match(s, 0u);  // B 基準で A を調整
        }
    } else if (d1 == 17u) {
        if (!matching(s) && load_preset(s, (uint8_t)(d2 & 0x0Fu))) {
            set_toast(s, "PRESET LOADED");
        }
    } else if (d1 == 18u) {
        save_preset(s, (uint8_t)(d2 & 0x0Fu), nullptr, 0u);
        set_toast(s, "PRESET SAVED");
    } else if (d1 >= 20u && d1 <= 25u) {
        apply_ch_cc(s, s->store.active_ch, (uint8_t)(d1 - 20u), d2);
    } else if (d1 >= 30u && d1 <= 35u) {
        apply_ch_cc(s, 0u, (uint8_t)(d1 - 30u), d2);
    } else if (d1 >= 40u && d1 <= 45u) {
        apply_ch_cc(s, 1u, (uint8_t)(d1 - 40u), d2);
    } else if (d1 == 50u) {
        if ((d2 >= 64u) != (s->store.config.eq_enabled != 0)) toggle_eq(s);
    } else if (d1 >= 51u && d1 <= 60u) {
        apply_eq_cc(s, (uint8_t)(d1 - 51u), d2);
    } else if (d1 == 81u && d2 >= 64u) {
        toggle_mute(s);
    } else if (d1 >= 90u && d1 <= 98u) {
        const uint32_t sid = (uint32_t)(d1 - 90u + 1u);
        int32_t sv = d2;
        if (sid == RESONA_SETTING_BYPASS || sid == RESONA_SETTING_LOOPBACK || sid == RESONA_SETTING_BT_ENABLE) {
            sv = d2 >= 64u ? 1 : 0;
        } else if (sid == RESONA_SETTING_INPUT_GAIN) {
            sv = (d2 == 64u) ? 0 : (((int)d2 * 40 + 63) / 127 - 20);
        } else if (sid == RESONA_SETTING_BLOCK_FRAMES) {
            sv = (d2 == 0u) ? 64 : (d2 == 1u ? 128 : 256);
        }
        apply_global_setting(s, sid, sv);
    } else if (d1 == 102u) {
        s->midi_sync_ports |= (uint8_t)(1u << (port & 7u));
        send_state_sysex(s, port);
    }
}

static void event(void *state, const resona_app_event *ev)
{
    AppState *s = static_cast<AppState *>(state);
    if (!ev) return;

    switch (ev->kind) {
    case RESONA_APP_EV_INPUT: {
        const resona_event &in = ev->u.input;
        if (s->in_menu) {
            handle_menu_input(s, in, ev->time_ms);
            return;
        }
        if (in.input == RESONA_INPUT_CUSTOMIZE && in.kind == RESONA_EVENT_LONG) {
            s->ch_banner_until_ms = 0u;
            s->menu_row = MENU_PRESETS;
            set_config_page(s, ConfigPage::Menu);
            set_config_audio(s, true, s->store.config.bypass);
            return;
        }
        if (s->muted) {
            if (in.input == RESONA_INPUT_CUSTOMIZE && in.kind == RESONA_EVENT_CLICK) toggle_mute(s);
            return;
        }
        if (in.input == RESONA_INPUT_SELECTOR && in.kind == RESONA_EVENT_LONG) {
            s->ch_banner_until_ms = 0u;
            s->key_locked = !s->key_locked;
            set_toast(s, s->key_locked ? "Key Locked" : "Key Unlocked", 1400u, s->key_locked);
            return;
        }
        if (s->key_locked &&
            ((in.input == RESONA_INPUT_SELECTOR &&
              (in.kind == RESONA_EVENT_TURN || in.kind == RESONA_EVENT_CLICK || in.kind == RESONA_EVENT_DOUBLE)) ||
             (in.input == RESONA_INPUT_CUSTOMIZE && in.kind == RESONA_EVENT_TURN))) {
            s->ch_banner_until_ms = 0u;
            set_toast(s, "Key Locked", 1200u, true);
            return;
        }
        if (s->ch_banner_until_ms > s->now_ms &&
            (in.kind == RESONA_EVENT_TURN || in.kind == RESONA_EVENT_CLICK || in.kind == RESONA_EVENT_DOUBLE)) {
            s->ch_banner_until_ms = 0u;
            s->dirty = true;
        }

        if (in.input == RESONA_INPUT_SELECTOR) {
            if (in.kind == RESONA_EVENT_TURN) {
                int next = ((int)s->focus + in.value) % (int)FOC_COUNT;
                if (next < 0) next += (int)FOC_COUNT;
                s->focus = (uint8_t)next;
                s->dirty = true;
            } else if (in.kind == RESONA_EVENT_CLICK) {
                reset_focused_control(s);
                s->midi_state_dirty = true;
            } else if (in.kind == RESONA_EVENT_DOUBLE) {
                save_store(s);
                set_toast(s, "SAVED CH A + B");
                send_midi_cc(s, 14u, 127u);
                mark_dirty(s);
            }
        } else if (in.input == RESONA_INPUT_CUSTOMIZE) {
            if (in.kind == RESONA_EVENT_TURN) {
                adjust_focused_control(s, in.value, ev->time_ms);
                s->midi_state_dirty = true;
            } else if (in.kind == RESONA_EVENT_CLICK) {
                const uint8_t requested = s->channel_switch == ChannelSwitch::FadeOut ? s->pending_ch : s->store.active_ch;
                switch_channel(s, requested ^ 1u);
                s->midi_state_dirty = true;
            }
        }
        break;
    }

    case RESONA_APP_EV_MIDI:
        handle_midi_event(s, ev);
        break;

    case RESONA_APP_EV_CHANGED: {
        if (ev->u.changed.what == RESONA_CHANGED_MODELS) {
            scan_assets(s);
            rebuild_audio_engine(s, true);
            mark_dirty(s);
        } else if (ev->u.changed.what == RESONA_CHANGED_GLOBAL && P->setting_get) {
            int32_t bf = s->block_frames;
            if (P->setting_get(RESONA_SETTING_BLOCK_FRAMES, &bf) == 0) {
                s->block_frames = bf;
            }
            int32_t mc = s->midi_channel;
            if (P->setting_get(RESONA_SETTING_MIDI_CHANNEL, &mc) == 0 && mc >= 0 && mc <= 16) {
                s->midi_channel = mc;
            }
            mark_dirty(s);
        }
        break;
    }

    case RESONA_APP_EV_TIMER: {
        if (ev->u.timer.id == kTimerChannelSwitch && s->channel_switch != ChannelSwitch::Idle &&
            (!P->millis || static_cast<int32_t>(P->millis() - s->switch_due) >= 0)) {
            finish_channel_switch(s);
            s->midi_state_dirty = true;
        }
        if (ev->u.timer.id == kTimerPoll && s->graph_begun && !s->h_post && g_post_retry < 40u) {
            // Post が生成できなかった場合は再試行（起動直後のメモリ確保競合対策）
            ++g_post_retry;
            rebuild_audio_engine(s, false);
        }
        if (ev->u.timer.id == kTimerPoll && P->meters) {
            uint8_t in_l = 0u, out_l = 0u, cpu = 0u;
            P->meters(&in_l, &out_l, &cpu);
            if (in_l != s->in_level || out_l != s->out_level || cpu != s->cpu_pct) {
                s->in_level = in_l;
                s->out_level = out_l;
                s->cpu_pct = cpu;
                if (out_l >= 9u) {
                    s->clip_until_ms = s->now_ms + 1200u;
                }
                s->dirty = true;
                if (s->midi_sync_ports) s->midi_meter_dirty = true;
            }
            if (s->midi_sync_ports) {
                const uint32_t elapsed_state = (uint32_t)(s->now_ms - s->last_midi_push_ms);
                const uint32_t elapsed_meter = (uint32_t)(s->now_ms - s->last_meter_push_ms);
                const bool send_state = (s->midi_state_dirty && elapsed_state >= 50u) ||
                                        (s->midi_meter_dirty && elapsed_meter >= 180u);
                if (send_state || s->midi_presets_dirty) {
                    for (uint32_t p : kMidiPorts) {
                        if (s->midi_sync_ports & (uint8_t)(1u << (p & 7u))) {
                            if (send_state) send_state_sysex(s, p);
                            if (s->midi_presets_dirty) send_preset_list_sysex(s, p);
                        }
                    }
                    if (send_state) {
                        s->midi_state_dirty = false;
                        s->midi_meter_dirty = false;
                        s->last_midi_push_ms = s->now_ms;
                        s->last_meter_push_ms = s->now_ms;
                    }
                    s->midi_presets_dirty = false;
                }
            }
            // Fall back to one routed Pre if the shared-NAM graph reports a fault.
            if (s->graph_ready && !s->shared_pre && !s->fallback_triggered && !s->h_fader[0] &&
                s->channel_switch == ChannelSwitch::Idle) {
                resona_effects_status st{};
                if (g_fx.status(&st) == 0 && st.faults > 0u) {
                    s->fallback_triggered = true;
                    if (commit_routes(s) != RESONA_OK) s->fallback_triggered = false;
                }
            }
        }
        break;
    }

    default:
        break;
    }
}

static void frame(void *state, uint32_t ms)
{
    AppState *s = static_cast<AppState *>(state);
    s->now_ms += ms;
    if (s->channel_switch != ChannelSwitch::Idle && (!s->switch_timer_started || P->millis)) {
        const uint32_t now = P->millis ? P->millis() : s->now_ms;
        if (static_cast<int32_t>(now - s->switch_due) >= 0) finish_channel_switch(s);
    }
    advance_match(s, ms);

    if ((s->toast_until_ms && s->now_ms >= s->toast_until_ms && s->toast[0]) ||
        (s->clip_until_ms && s->now_ms >= s->clip_until_ms) ||
        (s->ch_banner_until_ms && s->now_ms >= s->ch_banner_until_ms)) {
        if (s->now_ms >= s->toast_until_ms) s->toast[0] = '\0';
        if (s->now_ms >= s->clip_until_ms) s->clip_until_ms = 0u;
        if (s->ch_banner_until_ms && s->now_ms >= s->ch_banner_until_ms) s->ch_banner_until_ms = 0u;
        s->dirty = true;
    }

    if (s->dirty) {
        draw_main(s);
    }
}

static const resona_app kApp = {
    RESONA_PLATFORM_VERSION, sizeof(resona_app),
    "org.nslab.liteamp-box", "LiteAmp", "1.3.0",
    sizeof(AppState), 16384u,
    init, event, frame,
};

}  // namespace

extern "C" RESONA_EXPORT const resona_app *resona_app_get(void)
{
    return &kApp;
}
