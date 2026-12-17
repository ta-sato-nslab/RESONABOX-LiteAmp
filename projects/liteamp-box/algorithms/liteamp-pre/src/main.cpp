// LiteAmp Pre (org.nslab.liteamp-pre)
// Exact port of LiteAmp's pre-NAM stage:
//   1. Unamplified-input 1-knob Noise Gate (2 ms attack, 80 ms release, 0 = hard OFF, >0 = -80+v dB)
//   2. Smoothed Input Gain (-24..+12 dB)
//   3. Gain-linked Pre-NAM EQ (bypassed when BASS_MODE >= 0.5 for GreatBasspre)
#include <stdint.h>
#include <resona/math.h>
#include <resona/module.h>
#include <resona/parameters.h>
#include "active_fade.h"

namespace {

enum Param : uint32_t {
    P_GATE = 0,       // 0..80 (0 = OFF, >0 = threshold -80 + amount dB)
    P_INPUT,          // -24..+12 dB
    P_BASS_MODE,      // 0 = guitar Pre-NAM EQ active, 1 = GreatBasspre full-range
    P_ACTIVE,         // 0..1 clickless channel fade
    P_FADER,          // 0 = pre processing, 1 = transparent post-NAM fader
    P_COUNT
};

const resona_param kParams[P_COUNT] = {
    {"GATE",       0.0f, 80.0f,  0.0f, "dB"},
    {"INPUT",    -24.0f, 12.0f,  0.0f, "dB"},
    {"BASS MODE",  0.0f,  1.0f,  0.0f, ""},
    {"ACTIVE",     0.0f,  1.0f,  1.0f, ""},
    {"FADER",      0.0f,  1.0f,  0.0f, ""},
};

struct Biquad {
    float b0, b1, b2, a1, a2;
    float z1, z2;

    void clear() { z1 = 0.0f; z2 = 0.0f; }
    void identity() { b0 = 1.0f; b1 = 0.0f; b2 = 0.0f; a1 = 0.0f; a2 = 0.0f; }

    float process(float x)
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        if (z1 > -1.0e-20f && z1 < 1.0e-20f) z1 = 0.0f;
        if (z2 > -1.0e-20f && z2 < 1.0e-20f) z2 = 0.0f;
        return y;
    }
};

static inline float clampf(float x, float lo, float hi)
{
    if (!(x == x)) return 0.0f;
    return x < lo ? lo : (x > hi ? hi : x);
}

static inline float db_to_lin(float db)
{
    if (db <= -95.0f) return 0.0f;
    return resona_db_to_lin(db);
}

static inline void set_biquad(Biquad &f, float b0, float b1, float b2, float a0, float a1, float a2)
{
    const float inv = 1.0f / a0;
    f.b0 = b0 * inv;
    f.b1 = b1 * inv;
    f.b2 = b2 * inv;
    f.a1 = a1 * inv;
    f.a2 = a2 * inv;
}

struct State {
    resona_parameter_inbox inbox;
    float sample_rate;

    // Parameter targets
    float gate_target;
    float input_db_param;
    float input_gain_target;
    bool bass_mode;
    bool fader_mode;
    float active_target;

    // Smoothed DSP state
    float gate_threshold;
    float gate_env;
    float gate_attack;
    float gate_release;
    float input_gain;
    float input_db_smooth;
    float pre_eq_amount;
    float pre_eq_update;
    ActiveFade active_fade;

    // Pre-NAM EQ filters
    Biquad pre_hpf;
    Biquad pre_peak;
    Biquad pre_lpf1;
    Biquad pre_lpf2;
};

static void update_pre_eq_coeffs(State &st, float amount)
{
    amount = clampf(amount, -1.0f, 1.0f);
    const bool negative = amount < 0.0f;
    const float magnitude = negative ? -amount : amount;
    const float sr = st.sample_rate;
    const float safe_nyq = sr * 0.45f;

    // 1st-order HPF: 20 Hz at 0 dB -> 200 Hz at +12 dB
    const float pos_amt = amount > 0.0f ? amount : 0.0f;
    float hp_freq = 20.0f + 180.0f * pos_amt;
    if (hp_freq > safe_nyq) hp_freq = safe_nyq;
    const float hp_half = RESONA_PI * hp_freq / sr;
    const float hp_c_sin = resona_sinf(hp_half);
    const float hp_c_cos = resona_cosf(hp_half);
    const float hp_t = hp_c_sin / (hp_c_cos > 1.0e-4f ? hp_c_cos : 1.0e-4f);
    const float hp_c = (1.0f - hp_t) / (1.0f + hp_t);
    set_biquad(st.pre_hpf, (1.0f + hp_c) * 0.5f, -(1.0f + hp_c) * 0.5f, 0.0f, 1.0f, -hp_c, 0.0f);

    // 2 kHz Peaking EQ
    const float peak_db = negative ? (1.5f * magnitude) : (3.0f * amount);
    const float peak_omega = 2.0f * RESONA_PI * 2000.0f / sr;
    const float peak_sin = resona_sinf(peak_omega);
    const float peak_cos = resona_cosf(peak_omega);
    const float peak_a = resona_db_to_lin(peak_db * 0.5f);  // 10^(dB/40)
    const float peak_q = negative ? 0.6f : 1.5f;
    const float peak_alpha = peak_sin / (2.0f * peak_q);
    set_biquad(st.pre_peak,
               1.0f + peak_alpha * peak_a, -2.0f * peak_cos, 1.0f - peak_alpha * peak_a,
               1.0f + peak_alpha / peak_a, -2.0f * peak_cos, 1.0f - peak_alpha / peak_a);

    // Dual 2nd-order Butterworth LPF: 20 kHz -> 5.8 kHz at +12 dB
    float lp_freq = 20000.0f - (20000.0f - 5800.0f) * pos_amt;
    if (lp_freq > safe_nyq) lp_freq = safe_nyq;
    const float lp_omega = 2.0f * RESONA_PI * lp_freq / sr;
    const float lp_cos = resona_cosf(lp_omega);
    const float lp_sin = resona_sinf(lp_omega);
    const float lp_alpha = lp_sin / (2.0f * 0.70710678f);
    set_biquad(st.pre_lpf1,
               (1.0f - lp_cos) * 0.5f, 1.0f - lp_cos, (1.0f - lp_cos) * 0.5f,
               1.0f + lp_alpha, -2.0f * lp_cos, 1.0f - lp_alpha);
    set_biquad(st.pre_lpf2,
               (1.0f - lp_cos) * 0.5f, 1.0f - lp_cos, (1.0f - lp_cos) * 0.5f,
               1.0f + lp_alpha, -2.0f * lp_cos, 1.0f - lp_alpha);

    st.pre_eq_update = amount;
}

static void apply_param(State &st, uint32_t idx, float val)
{
    switch (idx) {
    case P_GATE: {
        const float amt = clampf(val, 0.0f, 80.0f);
        st.gate_target = (amt <= 0.0001f) ? 0.0f : db_to_lin(-80.0f + amt);
        break;
    }
    case P_INPUT:
        st.input_db_param = clampf(val, -24.0f, 12.0f);
        st.input_gain_target = db_to_lin(st.input_db_param);
        break;
    case P_BASS_MODE:
        st.bass_mode = (val >= 0.5f);
        break;
    case P_ACTIVE:
        st.active_target = (val >= 0.5f) ? 1.0f : 0.0f;
        break;
    case P_FADER:
        st.fader_mode = val >= 0.5f;
        break;
    default:
        break;
    }
}

void reset(void *s)
{
    State &st = *static_cast<State *>(s);
    st.gate_threshold = st.gate_target;
    st.gate_env = 0.0f;
    st.input_gain = st.input_gain_target;
    st.input_db_smooth = st.input_db_param;
    const float eq_t = st.bass_mode ? 0.0f : (st.input_db_param >= 0.0f ? st.input_db_param / 12.0f : st.input_db_param / 24.0f);
    st.pre_eq_amount = eq_t;
    st.pre_eq_update = -2.0f;
    st.active_fade.init(st.sample_rate, st.fader_mode ? 0.0f : st.active_target);
    if (st.fader_mode) st.active_fade.target(st.active_target);
    st.pre_hpf.identity();  st.pre_hpf.clear();
    st.pre_peak.identity(); st.pre_peak.clear();
    st.pre_lpf1.identity(); st.pre_lpf1.clear();
    st.pre_lpf2.identity(); st.pre_lpf2.clear();
}

void init(void *s, const resona_host *host)
{
    State &st = *static_cast<State *>(s);
    st.inbox = {};
    st.sample_rate = (host && host->sample_rate > 0u) ? (float)host->sample_rate : 48000.0f;
    st.gate_attack = 1.0f - resona_expf(-1.0f / (0.002f * st.sample_rate));
    st.gate_release = 1.0f - resona_expf(-1.0f / (0.080f * st.sample_rate));
    for (uint32_t i = 0u; i < P_COUNT; ++i) {
        apply_param(st, i, kParams[i].def);
    }
    reset(s);
}

void set_param(void *s, uint32_t index, float value)
{
    State &st = *static_cast<State *>(s);
    if (index < P_COUNT) {
        resona_parameter_publish(&st.inbox, index, value);
    }
}

float get_param(const void *s, uint32_t index)
{
    const State &st = *static_cast<const State *>(s);
    switch (index) {
    case P_GATE:      return st.gate_target <= 0.0f ? 0.0f : (80.0f + 20.0f * resona_log2f(st.gate_target) * 0.30103f);
    case P_INPUT:     return st.input_db_param;
    case P_BASS_MODE: return st.bass_mode ? 1.0f : 0.0f;
    case P_ACTIVE:    return st.active_target;
    case P_FADER:     return st.fader_mode ? 1.0f : 0.0f;
    default:          return 0.0f;
    }
}

void process(void *s, const float *const *inputs, float *const *outputs, uint32_t frames)
{
    State &st = *static_cast<State *>(s);
    const float *in = inputs[0];
    float *out = outputs[0];

    float vals[12];
    const uint32_t pending = resona_parameter_consume(&st.inbox, vals);
    const bool was_fader = st.fader_mode;
    for (uint32_t i = 0u; i < P_COUNT; ++i) {
        if (pending & (1u << i)) {
            apply_param(st, i, vals[i]);
        }
    }

    if (!was_fader && st.fader_mode) st.active_fade.init(st.sample_rate, 0.0f);
    st.active_fade.target(st.active_target);

    // 非アクティブ（フェード完了後）は処理を丸ごとスキップして CPU を節約する
    if (st.active_fade.silent()) {
        for (uint32_t i = 0u; i < frames; ++i) out[i] = 0.0f;
        return;
    }

    if (st.fader_mode) {
        for (uint32_t i = 0u; i < frames; ++i) out[i] = in[i] * st.active_fade.next();
        return;
    }

    const float pre_eq_target = st.bass_mode ? 0.0f
        : (st.input_db_param >= 0.0f ? (st.input_db_param / 12.0f) : (st.input_db_param / 24.0f));

    for (uint32_t i = 0u; i < frames; ++i) {
        const float x = clampf(in[i], -8.0f, 8.0f);

        st.input_gain += 0.0025f * (st.input_gain_target - st.input_gain);
        st.pre_eq_amount += 0.0025f * (pre_eq_target - st.pre_eq_amount);

        if (st.gate_target <= 0.0f) {
            st.gate_threshold = 0.0f;
            st.gate_env = 0.0f;
        } else {
            st.gate_threshold += 0.0025f * (st.gate_target - st.gate_threshold);
        }

        float v = x;
        const float level = resona_fabsf(v);
        if (st.gate_threshold > 0.0f) {
            const float c = (level > st.gate_env) ? st.gate_attack : st.gate_release;
            st.gate_env += c * (level - st.gate_env);
            if (st.gate_env < st.gate_threshold) {
                v = 0.0f;
            }
        } else {
            st.gate_env = level;
        }

        out[i] = clampf(v * st.input_gain, -8.0f, 8.0f);
    }

    // Apply Pre-NAM EQ across the block (matching LiteAmp::ApplyPreInputEQ)
    const float abs_amt = resona_fabsf(st.pre_eq_amount);
    if (st.bass_mode || abs_amt <= 0.0001f) {
        if (st.pre_eq_update >= -1.0f && resona_fabsf(st.pre_eq_update) > 0.0f) {
            st.pre_hpf.clear();
            st.pre_peak.clear();
            st.pre_lpf1.clear();
            st.pre_lpf2.clear();
            st.pre_eq_update = -2.0f;
        }
    } else {
        if (st.pre_eq_update < -1.0f || resona_fabsf(st.pre_eq_amount - st.pre_eq_update) > 0.0005f) {
            update_pre_eq_coeffs(st, st.pre_eq_amount);
        }

        for (uint32_t i = 0u; i < frames; ++i) {
            float v = st.pre_hpf.process(out[i]);
            v = st.pre_peak.process(v);
            v = st.pre_lpf1.process(v);
            out[i] = clampf(st.pre_lpf2.process(v), -8.0f, 8.0f);
        }
    }

    // Fade the final signal so filter tails cannot escape the active gain.
    for (uint32_t i = 0u; i < frames; ++i) out[i] *= st.active_fade.next();
}

const resona_module kModule = {
    RESONA_MODULE_ABI, sizeof(resona_module),
    "org.nslab.liteamp-box.fx.pre", "LiteAmp Pre", "1.3.0",
    RESONA_LAYOUT_MONO, RESONA_RATE_48000,
    sizeof(State), P_COUNT, kParams, nullptr,
    init, reset, set_param, process, nullptr, nullptr, get_param,
    nullptr, nullptr, RESONA_MEMORY_FAST
};

}  // namespace

extern "C" RESONA_EXPORT const resona_module *resona_module_get(void)
{
    return &kModule;
}

