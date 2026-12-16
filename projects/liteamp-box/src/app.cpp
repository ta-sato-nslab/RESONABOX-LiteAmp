// LiteAmp for RESONA BOX (org.nslab.liteamp-box)
// Developer: n-s-lab.tokyo
//
// Architecture:
//   Guitar -> [CH A: liteamp-pre -> Factory NAM] \
//                                                 +-> [Shared Factory Cab (or OFF)] -> [Shared liteamp-post] -> Out
//   Guitar -> [CH B: liteamp-pre -> Factory NAM] /
//
// Controls (Main View):
//   Enc1 (SELECTOR)  turn: move focus (AMP -> CAB -> GATE -> INPUT -> OUTPUT -> COLOR -> DELAY)
//                    click: reset focused knob to default (or cycle AMP/CAB forward)
//                    double-click: save both channels & settings to persistent app storage
//                    long-press: open Settings / Diagnostics drawer (LATENCY, 2CH Mode, Copy CH, About)
//   Enc2 (CUSTOMIZE) turn: adjust focused parameter / model immediately
//                    click: instant CH A <-> CH B switch (updates neon UI & physical RGB LED)
//                    long-press: toggle clickless MUTE (tuning break)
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

// Set to false to hide the top-right latency indicator completely.
static constexpr bool kShowLatencyBadge = true;

static const resona_platform *P = nullptr;
static resona::Effects g_fx;

static constexpr uint32_t kNumAmps = 7u;
static constexpr uint32_t kNumCabs = 3u;
static constexpr uint32_t kCabOff = 3u;
static constexpr uint32_t kStoreMagic = 0x4C413130u;  // 'LA10'
static constexpr uint32_t kTimerPoll = 1u;

struct AmpModelInfo {
    const char *name;
    uint8_t r, g, b;
};

// Exact LiteAmp amp models and neon accent palette
static const AmpModelInfo kAmps[kNumAmps] = {
    {"BuzzHigain",   0xD3, 0xA3, 0x4A},  // 0: Buzz ochre
    {"GreatBasspre", 0xFF, 0xE0, 0x4D},  // 1: GreatBasspre yellow
    {"JetDrive",     0x3F, 0x9C, 0xFF},  // 2: Jet blue
    {"JuiceFuzz",    0xFF, 0x8A, 0x22},  // 3: Juice orange
    {"JuiceHigain",  0xFF, 0x8A, 0x22},  // 4: Juice orange
    {"SonicDrive",   0xFF, 0x40, 0x55},  // 5: Sonic red (default CH B / lead)
    {"VirtualFuzz",  0x28, 0xE0, 0xA5},  // 6: Virtual emerald
};

static const char *const kCabNames[4] = {
    "Rock",
    "Straight",
    "Vintage",
    "OFF",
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

enum DualMode : uint8_t {
    DUAL_PARALLEL = 0,  // Both NAMs active continuously, 0 ms crossfade
    DUAL_STANDBY  = 1,  // Both NAMs resident in RAM, inactive NAM paused
};

enum MenuRow : uint8_t {
    MENU_DUAL_MODE = 0,
    MENU_LATENCY,
    MENU_COPY_CH,
    MENU_SAVE,
    MENU_BACK,
    MENU_COUNT
};

struct ChannelParams {
    uint8_t amp;          // 0..6
    int16_t gate_tenths;  // 0..800 (0 = OFF, 10..800 => 1.0..80.0 dB amount)
    int16_t input_half;   // -48..+24 (-24.0..+12.0 dB in 0.5 dB steps)
    uint8_t out_norm;     // 0..100 normalized OutputTaper position (80 = 0.0 dB)
    int8_t color_pct;     // -100..+100 %
    uint8_t delay_pct;    // 0..100 %
};

struct PersistentStore {
    uint32_t magic;
    ChannelParams ch[2];
    uint8_t cab;          // 0..3 (3 = OFF)
    uint8_t active_ch;    // 0 or 1
    uint8_t dual_mode;    // 0: PARALLEL, 1: STANDBY
    uint8_t reserved;
};

struct AppState {
    PersistentStore store;

    // Discovered storage entry IDs (0 if missing / simulator preview)
    uint32_t nam_entry_ids[kNumAmps];
    uint32_t cab_entry_ids[kNumCabs];
    bool has_pre_pack;
    bool has_post_pack;

    // Effect graph handles (Pre A + Pre B in parallel -> single hardware NAM -> shared Cab -> shared Post)
    bool graph_begun;
    bool graph_ready;
    int last_graph_err;
    resona_effect_handle h_pre[2];
    resona_effect_handle h_nam;
    resona_effect_handle h_cab;
    resona_effect_handle h_post;
    uint8_t loaded_amp;
    uint8_t loaded_cab;

    // UI & performance state
    uint8_t focus;        // FocusItem
    bool in_menu;
    uint8_t menu_row;
    bool muted;
    int32_t block_frames; // 64, 128, 256

    // Meters & status
    uint8_t in_level;     // 0..9
    uint8_t out_level;    // 0..9
    uint8_t cpu_pct;      // 0..100+
    uint32_t clip_until_ms;
    uint32_t toast_until_ms;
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

// Exact LiteAmp OutputTaper: maps normalized [0..100] -> [-96..+24] dB
static float output_norm_to_db(uint8_t norm_pct)
{
    if (norm_pct == 0u) return -96.0f;
    const float x = (float)norm_pct * 0.01f;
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

static void set_toast(AppState *s, const char *msg, uint32_t dur_ms = 1200u)
{
    uint32_t i = 0u;
    while (msg && msg[i] && i < sizeof(s->toast) - 1u) {
        s->toast[i] = msg[i];
        ++i;
    }
    s->toast[i] = '\0';
    s->toast_until_ms = s->now_ms + dur_ms;
    s->dirty = true;
}

static void set_defaults(PersistentStore &st)
{
    st.magic = kStoreMagic;
    // CH A default: SonicDrive clean/crunch (same-head 2ch ready for 0ms instant switch!)
    st.ch[0].amp = 5u;          // SonicDrive
    st.ch[0].gate_tenths = 0;   // OFF
    st.ch[0].input_half = -16;  // -8.0 dB (edge-of-breakup crunch)
    st.ch[0].out_norm = 83u;    // +3.6 dB level compensation for clean/crunch
    st.ch[0].color_pct = 0;
    st.ch[0].delay_pct = 15u;

    // CH B default: SonicDrive high-gain lead
    st.ch[1].amp = 5u;          // SonicDrive
    st.ch[1].gate_tenths = 220; // -58.0 dB threshold
    st.ch[1].input_half = 12;   // +6.0 dB (saturated lead)
    st.ch[1].out_norm = 80u;    // 0.0 dB
    st.ch[1].color_pct = 25;
    st.ch[1].delay_pct = 35u;

    st.cab = 1u;                // Straight
    st.active_ch = 0u;          // Start on CH A
    st.dual_mode = DUAL_PARALLEL;
    st.reserved = 0u;
}

static void validate_store(PersistentStore &st)
{
    if (st.magic != kStoreMagic) {
        set_defaults(st);
        return;
    }
    for (int c = 0; c < 2; ++c) {
        if (st.ch[c].amp >= kNumAmps) st.ch[c].amp = 5u;
        st.ch[c].gate_tenths = (int16_t)clampi(st.ch[c].gate_tenths, 0, 800);
        st.ch[c].input_half = (int16_t)clampi(st.ch[c].input_half, -48, 24);
        if (st.ch[c].out_norm > 100u) st.ch[c].out_norm = 80u;
        st.ch[c].color_pct = (int8_t)clampi(st.ch[c].color_pct, -100, 100);
        if (st.ch[c].delay_pct > 100u) st.ch[c].delay_pct = 0u;
    }
    if (st.cab > kCabOff) st.cab = 1u;
    st.active_ch &= 1u;
    if (st.dual_mode > DUAL_STANDBY) st.dual_mode = DUAL_PARALLEL;
}

static void save_store(AppState *s)
{
    if (P && P->app_store_write) {
        P->app_store_write(0u, &s->store, sizeof(s->store));
    }
}

static void update_physical_led(AppState *s)
{
    if (!P || !P->rgb_set) return;
    const uint8_t amp = s->store.ch[s->store.active_ch & 1u].amp;
    const AmpModelInfo &info = kAmps[amp < kNumAmps ? amp : 5u];
    if (s->muted) {
        resona_rgb_config cfg = {
            RESONA_RGB_VERSION, sizeof(resona_rgb_config),
            RESONA_RGB_BREATHE, 1400u,
            info.r, info.g, info.b, 180u,
            0u, 0u, 0u, 0u
        };
        P->rgb_set(&cfg);
    } else {
        resona_rgb_config cfg = resona_rgb_solid(info.r, info.g, info.b, 210u);
        P->rgb_set(&cfg);
    }
}

static void scan_assets(AppState *s)
{
    for (uint32_t i = 0u; i < kNumAmps; ++i) s->nam_entry_ids[i] = RESONA_EFFECT_AUTO_MODEL;
    for (uint32_t i = 0u; i < kNumCabs; ++i) s->cab_entry_ids[i] = RESONA_EFFECT_AUTO_MODEL;
    s->has_pre_pack = false;
    s->has_post_pack = false;

    if (!P || !P->entry_count || !P->entry_info) return;
    const int n = P->entry_count();
    uint32_t first_nam = RESONA_EFFECT_AUTO_MODEL;
    uint32_t first_ir = RESONA_EFFECT_AUTO_MODEL;

    for (int i = 0; i < n; ++i) {
        resona_entry_info en;
        memset(&en, 0, sizeof(en));
        if (P->entry_info((uint32_t)i, &en) != RESONA_OK) continue;

        if (en.kind == RESONA_ENTRY_NAM) {
            const uint32_t idx = RESONA_ENTRY_INDEX(en.id);
            if (first_nam == RESONA_EFFECT_AUTO_MODEL) first_nam = idx;
            for (uint32_t a = 0u; a < kNumAmps; ++a) {
                if (streq_ci(en.name, kAmps[a].name)) {
                    s->nam_entry_ids[a] = idx;
                }
            }
        } else if (en.kind == RESONA_ENTRY_IR) {
            const uint32_t idx = RESONA_ENTRY_INDEX(en.id);
            if (first_ir == RESONA_EFFECT_AUTO_MODEL) first_ir = idx;
            for (uint32_t c = 0u; c < kNumCabs; ++c) {
                if (streq_ci(en.name, kCabNames[c])) {
                    s->cab_entry_ids[c] = idx;
                }
            }
        } else if (en.kind == RESONA_ENTRY_PACK) {
            if (streq_ci(en.name, "LiteAmp Pre")) s->has_pre_pack = true;
            if (streq_ci(en.name, "LiteAmp Post")) s->has_post_pack = true;
        }
    }

    for (uint32_t a = 0u; a < kNumAmps; ++a) {
        if (s->nam_entry_ids[a] == RESONA_EFFECT_AUTO_MODEL) s->nam_entry_ids[a] = first_nam;
    }
    for (uint32_t c = 0u; c < kNumCabs; ++c) {
        if (s->cab_entry_ids[c] == RESONA_EFFECT_AUTO_MODEL) s->cab_entry_ids[c] = first_ir;
    }
}

static void push_pre_params(AppState *s, uint8_t ch)
{
    if (!s->h_pre[ch]) return;
    const ChannelParams &cp = s->store.ch[ch];
    const bool is_active = (s->store.active_ch == ch);
    g_fx.param(s->h_pre[ch], 0u, (float)cp.gate_tenths * 0.1f);
    g_fx.param(s->h_pre[ch], 1u, (float)cp.input_half * 0.5f);
    g_fx.param(s->h_pre[ch], 2u, (cp.amp == 1u) ? 1.0f : 0.0f);  // GreatBasspre = full-range
    g_fx.param(s->h_pre[ch], 3u, is_active ? 1.0f : 0.0f);
}

static void push_post_params(AppState *s)
{
    if (!s->h_post) return;
    const ChannelParams &cp = s->store.ch[s->store.active_ch & 1u];
    const float cab_mode = (s->store.cab >= kCabOff) ? 0.0f : (s->store.cab == 2u ? 2.0f : 1.0f);
    g_fx.param(s->h_post, 0u, (float)cp.color_pct);
    g_fx.param(s->h_post, 1u, (float)cp.delay_pct);
    g_fx.param(s->h_post, 2u, output_norm_to_db(cp.out_norm));
    g_fx.param(s->h_post, 3u, cab_mode);
    g_fx.param(s->h_post, 4u, s->muted ? 1.0f : 0.0f);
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
    // Neutral flat Cab settings: LOW CUT min (0.0), HIGH CUT max (1.0), LEVEL 0dB (0.5)
    g_fx.param(h, 0u, 0.0f);
    g_fx.param(h, 1u, 1.0f);
    g_fx.param(h, 2u, 0.5f);
}

// Commit routes: Pre A & Pre B run in parallel (clickless 4ms crossfade via P_ACTIVE)
// feeding the single hardware NAM -> shared Cab (or bypass) -> shared Post
static int commit_routes(AppState *s)
{
    if (!s->graph_begun || !s->h_pre[0] || !s->h_pre[1] || !s->h_nam || !s->h_post) {
        return -1;
    }

    const uint8_t act = s->store.active_ch & 1u;
    const uint8_t inact = act ^ 1u;
    const bool use_cab = (s->store.cab < kCabOff) && (s->h_cab != 0u);
    const uint32_t post_stage = use_cab ? s->h_cab : s->h_post;

    g_fx.clear_error();
    g_fx.clear_routes();

    if (s->store.dual_mode == DUAL_PARALLEL) {
        // Both Pre stages run continuously (preserving independent Gate & Pre-EQ histories)
        // and sum into the NAM engine; inactive Pre fades smoothly to 0 via P_ACTIVE.
        g_fx.enable(s->h_pre[0], true);
        g_fx.enable(s->h_pre[1], true);
        g_fx.connect(g_fx.Guitar, s->h_pre[0], 1.0f);
        g_fx.connect(g_fx.Guitar, s->h_pre[1], 1.0f);
        g_fx.connect(s->h_pre[0], s->h_nam, 1.0f);
        g_fx.connect(s->h_pre[1], s->h_nam, 1.0f);
    } else {
        g_fx.enable(s->h_pre[act], true);
        g_fx.enable(s->h_pre[inact], false);
        g_fx.connect(g_fx.Guitar, s->h_pre[act], 1.0f);
        g_fx.connect(s->h_pre[act], s->h_nam, 1.0f);
    }

    g_fx.enable(s->h_nam, true);
    g_fx.connect(s->h_nam, post_stage, 1.0f);

    if (use_cab) {
        g_fx.enable(s->h_cab, true);
        g_fx.connect(s->h_cab, s->h_post, 1.0f);
    } else if (s->h_cab) {
        g_fx.enable(s->h_cab, false);
    }

    g_fx.enable(s->h_post, true);
    g_fx.output(s->h_post, 1.0f);
    g_fx.capture(s->h_post, 1.0f);

    // Preserve USB & Bluetooth stereo backing audio playback
    g_fx.connect(g_fx.Usb, g_fx.Output, 1.0f, 0, 0);
    g_fx.connect(g_fx.Usb, g_fx.Output, 1.0f, 1, 1);
    g_fx.connect(g_fx.Bluetooth, g_fx.Output, 1.0f, 0, 0);
    g_fx.connect(g_fx.Bluetooth, g_fx.Output, 1.0f, 1, 1);

    const int rc = g_fx.commit();
    s->last_graph_err = rc;
    s->graph_ready = (rc == 0);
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
    const uint8_t want_amp = s->store.ch[act_ch].amp;

    bool need_unwire = force_recreate;
    if (!s->h_nam || s->loaded_amp != want_amp) need_unwire = true;
    if (s->store.cab < kCabOff && (!s->h_cab || s->loaded_cab != s->store.cab)) need_unwire = true;

    if (need_unwire && s->graph_ready) {
        g_fx.clear_error();
        g_fx.clear_routes();
        g_fx.commit();
        s->graph_ready = false;
    }

    if (force_recreate) {
        if (s->h_nam) { g_fx.destroy(s->h_nam); s->h_nam = 0u; }
        if (s->h_cab) { g_fx.destroy(s->h_cab); s->h_cab = 0u; }
    }

    for (int c = 0; c < 2; ++c) {
        if (!s->h_pre[c]) {
            g_fx.clear_error();
            s->h_pre[c] = g_fx.pack("org.nslab.liteamp-pre");
        }
    }

    if (!s->h_nam || s->loaded_amp != want_amp) {
        if (s->h_nam) {
            g_fx.clear_error();
            g_fx.destroy(s->h_nam);
            s->h_nam = 0u;
        }
        const uint32_t mid = s->nam_entry_ids[want_amp];
        g_fx.clear_error();
        s->h_nam = g_fx.factory(RESONA_ENGINE_NAM, mid, 0u);
        s->loaded_amp = want_amp;
        init_flat_nam(s->h_nam);
    }

    if (s->store.cab < kCabOff) {
        const uint8_t want_cab = s->store.cab;
        if (!s->h_cab || s->loaded_cab != want_cab) {
            if (s->h_cab) {
                g_fx.clear_error();
                g_fx.destroy(s->h_cab);
                s->h_cab = 0u;
            }
            const uint32_t cid = s->cab_entry_ids[want_cab];
            g_fx.clear_error();
            s->h_cab = g_fx.factory(RESONA_ENGINE_CAB, cid, 0u);
            s->loaded_cab = want_cab;
            init_flat_cab(s->h_cab);
        }
    }

    if (!s->h_post) {
        g_fx.clear_error();
        s->h_post = g_fx.pack("org.nslab.liteamp-post");
        if (!s->h_post) {
            char msg[40] = "Post err ";
            int e = -g_fx.error(); int n = 9;
            if (e >= 10) msg[n++] = (char)(48 + e / 10);
            msg[n++] = (char)(48 + e % 10); msg[n] = 0;
            P->log(msg);
        }
    }

    push_pre_params(s, 0u);
    push_pre_params(s, 1u);
    push_post_params(s);
    commit_routes(s);
}

static void switch_channel(AppState *s, uint8_t next_ch)
{
    next_ch &= 1u;
    if (s->store.active_ch == next_ch) return;
    const uint8_t prev_amp = s->store.ch[s->store.active_ch & 1u].amp;
    const uint8_t next_amp = s->store.ch[next_ch].amp;
    s->store.active_ch = next_ch;

    if (prev_amp == next_amp && s->h_nam && s->graph_ready) {
        // Same amp head on CH A & CH B -> true 0 ms gapless parameter & Pre-stage crossfade!
        push_pre_params(s, 0u);
        push_pre_params(s, 1u);
        push_post_params(s);
        if (s->store.dual_mode == DUAL_STANDBY) {
            commit_routes(s);
        }
    } else {
        // Different amp heads -> fast hot-swap of NAM node while keeping Pre/Cab/Post (delay tail!) alive
        rebuild_audio_engine(s, false);
    }
    update_physical_led(s);
    s->dirty = true;
}

static void toggle_mute(AppState *s)
{
    s->muted = !s->muted;
    push_post_params(s);
    update_physical_led(s);
    set_toast(s, s->muted ? "MUTED" : "LIVE", 900u);
    s->dirty = true;
}

static void reset_focused_control(AppState *s)
{
    ChannelParams &cp = s->store.ch[s->store.active_ch & 1u];
    switch (s->focus) {
    case FOC_AMP:
        cp.amp = (uint8_t)((cp.amp + 1u) % kNumAmps);
        rebuild_audio_engine(s, false);
        update_physical_led(s);
        break;
    case FOC_CAB:
        s->store.cab = (uint8_t)((s->store.cab + 1u) % 4u);
        rebuild_audio_engine(s, false);
        break;
    case FOC_GATE:
        cp.gate_tenths = 0;
        push_pre_params(s, s->store.active_ch);
        break;
    case FOC_INPUT:
        cp.input_half = 0;
        push_pre_params(s, s->store.active_ch);
        break;
    case FOC_OUTPUT:
        cp.out_norm = 80u;  // 0.0 dB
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
        break;
    }
    s->dirty = true;
}

static void adjust_focused_control(AppState *s, int delta)
{
    if (delta == 0) return;
    ChannelParams &cp = s->store.ch[s->store.active_ch & 1u];
    switch (s->focus) {
    case FOC_AMP: {
        int next = ((int)cp.amp + delta) % (int)kNumAmps;
        if (next < 0) next += (int)kNumAmps;
        cp.amp = (uint8_t)next;
        rebuild_audio_engine(s, false);
        update_physical_led(s);
        break;
    }
    case FOC_CAB: {
        int next = ((int)s->store.cab + delta) % 4;
        if (next < 0) next += 4;
        s->store.cab = (uint8_t)next;
        rebuild_audio_engine(s, false);
        break;
    }
    case FOC_GATE:
        cp.gate_tenths = (int16_t)clampi((int)cp.gate_tenths + delta * 20, 0, 800);  // 2.0 dB/detent
        push_pre_params(s, s->store.active_ch);
        break;
    case FOC_INPUT:
        cp.input_half = (int16_t)clampi((int)cp.input_half + delta, -48, 24);         // 0.5 dB/detent
        push_pre_params(s, s->store.active_ch);
        break;
    case FOC_OUTPUT:
        cp.out_norm = (uint8_t)clampi((int)cp.out_norm + delta * 2, 0, 100);          // OutputTaper
        push_post_params(s);
        break;
    case FOC_COLOR:
        cp.color_pct = (int8_t)clampi((int)cp.color_pct + delta * 5, -100, 100);      // 5%/detent
        push_post_params(s);
        break;
    case FOC_DELAY:
        cp.delay_pct = (uint8_t)clampi((int)cp.delay_pct + delta * 5, 0, 100);        // 5%/detent
        push_post_params(s);
        break;
    default:
        break;
    }
    s->dirty = true;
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

static void draw_knob_dial(const resona_ui *ui, const AppState *s, int32_t cx, int32_t cy,
                           float norm01, bool focused, bool bipolar,
                           const char *label, const char *val_str,
                           uint16_t accent, uint16_t accent_dim)
{
    if (norm01 < 0.0f) norm01 = 0.0f;
    if (norm01 > 1.0f) norm01 = 1.0f;

    const uint16_t ring_base = focused ? accent : rgb565(52, 62, 78);
    const uint16_t body_col = focused ? rgb565(28, 35, 48) : rgb565(20, 25, 34);
    const int32_t r = 17;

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
        draw_box_frame(ui, cx - 16, cy - 16, 32, 32, body_col, ring_base, focused ? 2 : 1);
    }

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

static void draw_menu_overlay(const resona_ui *ui, const AppState *s, uint16_t accent)
{
    draw_box_frame(ui, 18, 14, 284, 144, rgb565(16, 20, 28), accent, 2);
    draw_text13(ui, s, 28, 20, accent, "LITEAMP SETTINGS");
    draw_text10(ui, s, 196, 22, rgb565(130, 142, 160), "n-s-lab.tokyo");
    ui->rect(ui->ctx, 26, 38, 268, 1, rgb565(48, 58, 74));

    char vals[MENU_COUNT][28];
    P->format(vals[MENU_DUAL_MODE], sizeof(vals[0]), "%s (CPU %u%%)",
              s->store.dual_mode == DUAL_PARALLEL ? "PARALLEL 0ms" : "HOT STANDBY",
              (unsigned)s->cpu_pct);

    const char *lat_lbl = (s->block_frames <= 64) ? "LIVE (64f)" : (s->block_frames <= 128 ? "BALANCED (128f)" : "MIX (256f)");
    P->format(vals[MENU_LATENCY], sizeof(vals[0]), "%s", lat_lbl);
    P->format(vals[MENU_COPY_CH], sizeof(vals[0]), s->store.active_ch == 0 ? "CH A -> CH B" : "CH B -> CH A");
    P->format(vals[MENU_SAVE], sizeof(vals[0]), "WRITE TO FLASH");
    P->format(vals[MENU_BACK], sizeof(vals[0]), "RETURN");

    static const char *const kRowNames[MENU_COUNT] = {
        "2CH ENGINE",
        "LATENCY",
        "COPY TONE",
        "SAVE STATE",
        "CLOSE",
    };

    for (uint8_t i = 0u; i < MENU_COUNT; ++i) {
        const int32_t ry = 43 + (int32_t)i * 19;
        const bool sel = (s->menu_row == i);
        if (sel) {
            ui->rect(ui->ctx, 24, ry - 1, 272, 17, rgb565(30, 38, 52));
            ui->rect(ui->ctx, 24, ry - 1, 3, 17, accent);
        }
        draw_text10(ui, s, 32, ry + 1, sel ? rgb565(245, 248, 255) : rgb565(160, 172, 190), kRowNames[i]);
        const int32_t vw = text10_w(s, vals[i]);
        draw_text10(ui, s, 290 - vw, ry + 1, sel ? accent : rgb565(215, 222, 235), vals[i]);
    }

    draw_text10(ui, s, 28, 141, rgb565(120, 132, 150), "E1:MOVE/ACT   E2:CHANGE   HOLD:EXIT");
}

static void draw_mute_overlay(const resona_ui *ui, const AppState *s, uint16_t accent)
{
    draw_box_frame(ui, 34, 38, 252, 96, rgb565(14, 17, 24), accent, 2);
    const char *title = "OUTPUT MUTED";
    const int32_t tw = text13_w(s, title);
    draw_text13(ui, s, 160 - tw / 2, 48, rgb565(255, 64, 85), title);

    const char *sub = "SILENT TUNING / STANDBY";
    const int32_t sw = text10_w(s, sub);
    draw_text10(ui, s, 160 - sw / 2, 68, rgb565(180, 190, 208), sub);

    // Live input activity bar so player can verify guitar signal while muted
    ui->rect(ui->ctx, 56, 88, 208, 14, rgb565(28, 34, 46));
    const int32_t fill = ((int32_t)s->in_level * 204) / 9;
    if (fill > 0) {
        ui->rect(ui->ctx, 58, 90, fill, 10, accent);
    }

    const char *hint = "PRESS OR HOLD ENC2 TO UNMUTE";
    const int32_t hw = text10_w(s, hint);
    draw_text10(ui, s, 160 - hw / 2, 112, accent, hint);
}

static void draw_main(AppState *s)
{
    uint16_t *px = nullptr;
    uint32_t stride = 0u;
    resona_ui *ui = P->screen_begin(&px, &stride);
    if (!ui) return;

    const uint8_t act_ch = s->store.active_ch & 1u;
    const ChannelParams &cp = s->store.ch[act_ch];
    const AmpModelInfo &amp_info = kAmps[cp.amp < kNumAmps ? cp.amp : 5u];
    const AmpModelInfo &other_info = kAmps[s->store.ch[act_ch ^ 1u].amp < kNumAmps ? s->store.ch[act_ch ^ 1u].amp : 5u];

    const uint16_t accent = rgb565(amp_info.r, amp_info.g, amp_info.b);
    const uint16_t accent_dim = dim_rgb(amp_info.r, amp_info.g, amp_info.b, 55u);
    const uint16_t other_col = dim_rgb(other_info.r, other_info.g, other_info.b, 70u);

    // 1. Dark 4U-rack faceplate background & subtle neon trim
    ui->clear(ui->ctx, rgb565(12, 15, 20));
    draw_box_frame(ui, 1, 1, 318, 170, rgb565(17, 21, 29), dim_rgb(amp_info.r, amp_info.g, amp_info.b, 35u), 1);

    // 2. Left IN / Right OUT segmented meters
    const bool clip_hold = (s->clip_until_ms > s->now_ms);
    draw_text10(ui, s, 4, 11, rgb565(125, 138, 158), "IN");
    draw_text10(ui, s, 298, 11, clip_hold ? rgb565(255, 64, 85) : rgb565(125, 138, 158), clip_hold ? "CLP" : "OUT");
    draw_vertical_meter(ui, 5, s->in_level, false, accent, accent_dim);
    draw_vertical_meter(ui, 307, s->out_level, clip_hold, accent, accent_dim);

    // 3. Top Header: LITEAMP wordmark + [CH A | CH B] switch pill + optional latency badge
    draw_text13(ui, s, 20, 5, rgb565(235, 240, 248), "LITEAMP");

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

    if (kShowLatencyBadge) {
        char lat_buf[24];
        const int32_t approx_tenths = (s->block_frames <= 64) ? 38 : (s->block_frames <= 128 ? 65 : 118);
        P->format(lat_buf, sizeof(lat_buf), "%df ~%d.%dms",
                  (int)s->block_frames, (int)(approx_tenths / 10), (int)(approx_tenths % 10));
        const int32_t lw = text10_w(s, lat_buf);
        draw_text10(ui, s, 294 - lw, 7, rgb565(120, 132, 150), lat_buf);
    }

    // 4. AMP & Shared CAB selector boxes (y=26..52)
    const bool foc_amp = (s->focus == FOC_AMP);
    const bool foc_cab = (s->focus == FOC_CAB);
    draw_box_frame(ui, 20, 26, 138, 25,
                   foc_amp ? rgb565(28, 35, 48) : rgb565(22, 27, 37),
                   foc_amp ? accent : rgb565(52, 62, 78), foc_amp ? 2 : 1);
    draw_text10(ui, s, 26, 32, foc_amp ? accent : rgb565(128, 140, 160), "AMP");
    draw_text13(ui, s, 54, 30, rgb565(240, 245, 252), amp_info.name);

    draw_box_frame(ui, 164, 26, 136, 25,
                   foc_cab ? rgb565(28, 35, 48) : rgb565(22, 27, 37),
                   foc_cab ? accent : rgb565(52, 62, 78), foc_cab ? 2 : 1);
    draw_text10(ui, s, 170, 32, foc_cab ? accent : rgb565(128, 140, 160), "CAB");
    draw_text13(ui, s, 204, 30, s->store.cab == kCabOff ? rgb565(255, 160, 60) : rgb565(240, 245, 252),
                kCabNames[s->store.cab <= kCabOff ? s->store.cab : 1u]);

    // 5. Five knobs in a row: GATE, INPUT, OUTPUT, COLOR, DELAY
    char v_gate[16], v_in[16], v_out[16], v_col[16], v_dly[16];
    if (cp.gate_tenths <= 0) {
        P->format(v_gate, sizeof(v_gate), "OFF");
    } else {
        const int thr_tenths = -800 + (int)cp.gate_tenths;
        P->format(v_gate, sizeof(v_gate), "%d dB", thr_tenths / 10);
    }

    const int in_tenths = (int)cp.input_half * 5;
    const int in_abs = in_tenths < 0 ? -in_tenths : in_tenths;
    P->format(v_in, sizeof(v_in), "%s%d.%d", in_tenths < 0 ? "-" : (in_tenths > 0 ? "+" : ""), in_abs / 10, in_abs % 10);

    const float out_db = output_norm_to_db(cp.out_norm);
    if (cp.out_norm == 0u || out_db <= -95.0f) {
        P->format(v_out, sizeof(v_out), "-INF");
    } else {
        const int out_t = (int)(out_db >= 0.0f ? (out_db * 10.0f + 0.5f) : (out_db * 10.0f - 0.5f));
        const int out_a = out_t < 0 ? -out_t : out_t;
        P->format(v_out, sizeof(v_out), "%s%d.%d", out_t < 0 ? "-" : (out_t > 0 ? "+" : ""), out_a / 10, out_a % 10);
    }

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
                   s->focus == FOC_GATE, false, "GATE", v_gate, accent, accent_dim);
    draw_knob_dial(ui, s, kKnobX[1], ky, (float)(cp.input_half + 48) / 72.0f,
                   s->focus == FOC_INPUT, true, "INPUT", v_in, accent, accent_dim);
    draw_knob_dial(ui, s, kKnobX[2], ky, (float)cp.out_norm / 100.0f,
                   s->focus == FOC_OUTPUT, false, "OUTPUT", v_out, accent, accent_dim);
    draw_knob_dial(ui, s, kKnobX[3], ky, (float)(cp.color_pct + 100) / 200.0f,
                   s->focus == FOC_COLOR, true, "COLOR", v_col, accent, accent_dim);
    draw_knob_dial(ui, s, kKnobX[4], ky, (float)cp.delay_pct / 100.0f,
                   s->focus == FOC_DELAY, false, "DELAY", v_dly, accent, accent_dim);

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
        ui->rect(ui->ctx, 156 - tw / 2 - 6, 152, tw + 12, 15, accent);
        draw_text10(ui, s, 156 - tw / 2, 153, rgb565(12, 15, 20), s->toast);
    } else if (!s->graph_ready && s->graph_begun) {
        draw_text10(ui, s, 72, 153, rgb565(255, 170, 60), "SIMULATOR / PACK PREVIEW");
    } else {
        const char *mode_tag = (s->store.dual_mode == DUAL_PARALLEL) ? "2CH:0ms" : "2CH:STBY";
        draw_text10(ui, s, 68, 153, rgb565(118, 130, 148), "E1:SEL  2x:SAVE  E2:A/B");
        const int32_t mw = text10_w(s, mode_tag);
        draw_text10(ui, s, 298 - mw, 153, accent_dim, mode_tag);
    }

    if (s->muted) {
        draw_mute_overlay(ui, s, accent);
    } else if (s->in_menu) {
        draw_menu_overlay(ui, s, accent);
    }

    P->screen_present(0, 0, 0, 0);
    s->dirty = false;
}

// ---- App lifecycle & input --------------------------------------------------

static void handle_menu_input(AppState *s, const resona_event &in)
{
    if (in.input == RESONA_INPUT_SELECTOR) {
        if (in.kind == RESONA_EVENT_TURN) {
            int next = ((int)s->menu_row + in.value) % (int)MENU_COUNT;
            if (next < 0) next += (int)MENU_COUNT;
            s->menu_row = (uint8_t)next;
            s->dirty = true;
        } else if (in.kind == RESONA_EVENT_LONG) {
            s->in_menu = false;
            s->dirty = true;
        } else if (in.kind == RESONA_EVENT_CLICK) {
            if (s->menu_row == MENU_DUAL_MODE) {
                s->store.dual_mode = (s->store.dual_mode == DUAL_PARALLEL) ? DUAL_STANDBY : DUAL_PARALLEL;
                commit_routes(s);
            } else if (s->menu_row == MENU_LATENCY) {
                const int32_t next_bf = (s->block_frames <= 64) ? 128 : (s->block_frames <= 128 ? 256 : 64);
                if (P->setting_set && P->setting_set(RESONA_SETTING_BLOCK_FRAMES, next_bf) == 0) {
                    s->block_frames = next_bf;
                }
            } else if (s->menu_row == MENU_COPY_CH) {
                const uint8_t src = s->store.active_ch & 1u;
                const uint8_t dst = src ^ 1u;
                s->store.ch[dst] = s->store.ch[src];
                rebuild_audio_engine(s, false);
                set_toast(s, src == 0 ? "COPIED A -> B" : "COPIED B -> A");
                s->in_menu = false;
            } else if (s->menu_row == MENU_SAVE) {
                save_store(s);
                set_toast(s, "SETTINGS SAVED");
                s->in_menu = false;
            } else if (s->menu_row == MENU_BACK) {
                s->in_menu = false;
            }
            s->dirty = true;
        }
    } else if (in.input == RESONA_INPUT_CUSTOMIZE) {
        if (in.kind == RESONA_EVENT_TURN && in.value != 0) {
            if (s->menu_row == MENU_DUAL_MODE) {
                s->store.dual_mode = (s->store.dual_mode == DUAL_PARALLEL) ? DUAL_STANDBY : DUAL_PARALLEL;
                commit_routes(s);
                s->dirty = true;
            } else if (s->menu_row == MENU_LATENCY) {
                int32_t next_bf = s->block_frames;
                if (in.value > 0) next_bf = (s->block_frames <= 64) ? 128 : 256;
                else next_bf = (s->block_frames >= 256) ? 128 : 64;
                if (next_bf != s->block_frames && P->setting_set &&
                    P->setting_set(RESONA_SETTING_BLOCK_FRAMES, next_bf) == 0) {
                    s->block_frames = next_bf;
                    s->dirty = true;
                }
            }
        } else if (in.kind == RESONA_EVENT_CLICK || in.kind == RESONA_EVENT_LONG) {
            s->in_menu = false;
            s->dirty = true;
        }
    }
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

    if (!P->app_store_read || P->app_store_read(0u, &s->store, sizeof(s->store)) != RESONA_OK) {
        set_defaults(s->store);
    }
    validate_store(s->store);

    s->focus = FOC_INPUT;
    s->in_menu = false;
    s->menu_row = 0u;
    s->muted = false;
    s->block_frames = 64;
    if (P->setting_get) {
        int32_t bf = 64;
        if (P->setting_get(RESONA_SETTING_BLOCK_FRAMES, &bf) == 0 && (bf == 64 || bf == 128 || bf == 256)) {
            s->block_frames = bf;
        }
    }

    if (P->input_config) {
        // Enable double-click on Enc1 for quick Save; instant press on Enc2 is off so Long-press Mute works
        P->input_config(RESONA_INPUT_SELECTOR, RESONA_INPUT_DOUBLE);
        P->input_config(RESONA_INPUT_CUSTOMIZE, 0u);
    }

    s->loaded_amp = 0xFFu;
    s->loaded_cab = 0xFFu;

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

static void event(void *state, const resona_app_event *ev)
{
    AppState *s = static_cast<AppState *>(state);
    if (!ev) return;

    switch (ev->kind) {
    case RESONA_APP_EV_INPUT: {
        const resona_event &in = ev->u.input;
        if (s->muted) {
            if (in.input == RESONA_INPUT_CUSTOMIZE &&
                (in.kind == RESONA_EVENT_CLICK || in.kind == RESONA_EVENT_LONG)) {
                toggle_mute(s);
            }
            return;
        }
        if (s->in_menu) {
            handle_menu_input(s, in);
            return;
        }

        if (in.input == RESONA_INPUT_SELECTOR) {
            if (in.kind == RESONA_EVENT_TURN) {
                int next = ((int)s->focus + in.value) % (int)FOC_COUNT;
                if (next < 0) next += (int)FOC_COUNT;
                s->focus = (uint8_t)next;
                s->dirty = true;
            } else if (in.kind == RESONA_EVENT_CLICK) {
                reset_focused_control(s);
            } else if (in.kind == RESONA_EVENT_DOUBLE) {
                save_store(s);
                set_toast(s, "SAVED CH A + B");
            } else if (in.kind == RESONA_EVENT_LONG) {
                s->in_menu = true;
                s->menu_row = 0u;
                s->dirty = true;
            }
        } else if (in.input == RESONA_INPUT_CUSTOMIZE) {
            if (in.kind == RESONA_EVENT_TURN) {
                adjust_focused_control(s, in.value);
            } else if (in.kind == RESONA_EVENT_CLICK) {
                switch_channel(s, s->store.active_ch ^ 1u);
            } else if (in.kind == RESONA_EVENT_LONG) {
                toggle_mute(s);
            }
        }
        break;
    }

    case RESONA_APP_EV_MIDI: {
        if (ev->u.midi.len >= 2u) {
            const uint8_t status = ev->u.midi.data[0] & 0xF0u;
            const uint8_t d1 = ev->u.midi.data[1];
            const uint8_t d2 = ev->u.midi.len >= 3u ? ev->u.midi.data[2] : 0u;
            if (status == 0xC0u) {
                // Program Change 0 -> CH A, 1 -> CH B
                if (d1 <= 1u) switch_channel(s, d1);
            } else if (status == 0xB0u && ev->u.midi.len >= 3u) {
                // CC #80 or #64: A/B channel switch; CC #81: Mute
                if (d1 == 80u || d1 == 64u) {
                    switch_channel(s, d2 >= 64u ? 1u : 0u);
                } else if (d1 == 81u && d2 >= 64u) {
                    toggle_mute(s);
                }
            }
        }
        break;
    }

    case RESONA_APP_EV_CHANGED: {
        if (ev->u.changed.what == RESONA_CHANGED_MODELS) {
            scan_assets(s);
            rebuild_audio_engine(s, true);
            s->dirty = true;
        } else if (ev->u.changed.what == RESONA_CHANGED_GLOBAL && P->setting_get) {
            int32_t bf = s->block_frames;
            if (P->setting_get(RESONA_SETTING_BLOCK_FRAMES, &bf) == 0) {
                s->block_frames = bf;
                s->dirty = true;
            }
        }
        break;
    }

    case RESONA_APP_EV_TIMER: {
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
            }
            // Runtime overload watch: if PARALLEL faults a NAM node, gracefully fall back to STANDBY
            if (s->graph_ready && s->store.dual_mode == DUAL_PARALLEL) {
                resona_effects_status st{};
                if (g_fx.status(&st) == 0 && st.faults > 0u) {
                    s->store.dual_mode = DUAL_STANDBY;
                    s->fallback_triggered = true;
                    rebuild_audio_engine(s, true);
                    set_toast(s, "AUTO -> HOT STANDBY", 1800u);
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

    if ((s->toast_until_ms && s->now_ms >= s->toast_until_ms && s->toast[0]) ||
        (s->clip_until_ms && s->now_ms >= s->clip_until_ms)) {
        if (s->now_ms >= s->toast_until_ms) s->toast[0] = '\0';
        if (s->now_ms >= s->clip_until_ms) s->clip_until_ms = 0u;
        s->dirty = true;
    }

    if (s->dirty) {
        draw_main(s);
    }
}

static const resona_app kApp = {
    RESONA_PLATFORM_VERSION, sizeof(resona_app),
    "org.nslab.liteamp-box", "LiteAmp", "1.0.0",
    sizeof(AppState), 16384u,
    init, event, frame,
};

}  // namespace

extern "C" RESONA_EXPORT const resona_app *resona_app_get(void)
{
    return &kApp;
}



