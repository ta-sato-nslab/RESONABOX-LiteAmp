// LiteAmp Post (org.nslab.liteamp-post)
// Exact port of LiteAmp's post-Cab stage (State placed in PSRAM to keep fast SRAM free for dual NAM):
//   1. Per-Cab compensation & Safety Trim (CAB OFF: -5 dB, Rock/Straight: -10 dB, Vintage: -12 dB)
//   2. Bidirectional COLOR shaper (-100..+100%, 0 = hard OFF)
//   3. 1-knob Analog-style Delay (0..100%, 0 = hard OFF, 250..650 ms + 0.7x tap + analog LPF feedback)
//   4. Smoothed Output Gain (-96..+24 dB) & clickless Mute
#include <stdint.h>
#include <resona/math.h>
#include <resona/module.h>
#include <resona/parameters.h>

namespace {

enum Param : uint32_t {
    P_COLOR = 0,     // -100..+100 %
    P_DELAY,         // 0..100 %
    P_OUTPUT,        // -96..+24 dB
    P_CAB_MODE,      // 0 = CAB OFF (-5 dB), 1 = Rock/Straight (-10 dB), 2 = Vintage (-12 dB)
    P_MUTE,          // 0 = unmuted, 1 = muted
    P_COUNT
};

const resona_param kParams[P_COUNT] = {
    {"COLOR",    -100.0f, 100.0f, 0.0f, "%"},
    {"DELAY",       0.0f, 100.0f, 0.0f, "%"},
    {"OUTPUT",    -96.0f,  24.0f, 0.0f, "dB"},
    {"CAB MODE",    0.0f,   2.0f, 1.0f, ""},
    {"MUTE",        0.0f,   1.0f, 0.0f, ""},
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

static inline float flush_denorm(float x)
{
    return (x > -1.0e-20f && x < 1.0e-20f) ? 0.0f : x;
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

static constexpr uint32_t kDelayCap = 16384u;  // 24 kHz ハーフレートで保持  // 24 kHz ハーフレートで 682 ms
static constexpr uint32_t kDelayMask = kDelayCap - 1u;
static constexpr uint32_t kDelayBufBytes = kDelayCap * 3u * sizeof(int16_t);

// 遅延メモリは int16 格納（±4.0 まで表現）。1インスタンスのPSRAM上限(約256KB)に収めるため
static inline int16_t dly_enc(float x)
{
    float v = x * 8192.0f;
    if (v > 32767.0f) v = 32767.0f;
    if (v < -32768.0f) v = -32768.0f;
    return (int16_t)v;
}
static inline float dly_dec(int16_t v) { return (float)v * (1.0f / 8192.0f); }

static const resona_buffer_request kBufferReqs[1] = {
    {1u, RESONA_MEMORY_PSRAM, kDelayBufBytes, 128u}
};

static const resona_memory_profile kMemProfile = {
    RESONA_MEMORY_VERSION, sizeof(resona_memory_profile), 1u, kBufferReqs
};

struct State {
    // Pointers into PSRAM buffer (3 x 128 KiB = 384 KiB)
    int16_t *delay_in;
    int16_t *delay_l;
    int16_t *delay_r;

    resona_parameter_inbox inbox;
    float sample_rate;

    // Targets
    float color_param;
    float delay_param;
    float output_db_param;
    float cab_mode_param;
    float mute_param;

    float color_target;
    float delay_target;
    float output_gain_target;
    float trim_gain;
    float mute_gain_target;

    // Smoothed state
    float color_smooth;
    float color_update;
    float delay_smooth;
    float output_gain;
    float mute_gain;
    // 24 kHz ハーフレート遅延ライン用
    uint32_t dly_phase;
    float dly_dry_prev;
    float dly_wet_hold;
    float dly_wet_lp;

    // Delay state
    uint32_t delay_wi;
    float delay_tone_n;
    float delay_tone_l;
    float delay_tone_r;

    // COLOR filters
    Biquad hpf1;
    Biquad hpf2;
    Biquad color_lpf;
    Biquad color_lowmid;
    Biquad color_high;
};

static void set_bell(Biquad &f, float freq, float db, float q, float sr)
{
    const float a = resona_db_to_lin(db * 0.5f);  // 10^(dB/40)
    const float w = 2.0f * RESONA_PI * freq / sr;
    const float sn = resona_sinf(w);
    const float cs = resona_cosf(w);
    const float al = sn / (2.0f * q);
    set_biquad(f, 1.0f + al * a, -2.0f * cs, 1.0f - al * a,
                  1.0f + al / a, -2.0f * cs, 1.0f - al / a);
}

static void update_color_coeffs(State &st, float signed_color)
{
    const bool negative = signed_color < 0.0f;
    const float c_norm = clampf(resona_fabsf(signed_color), 0.0f, 100.0f) * 0.01f;
    const float sr = st.sample_rate;
    const float nyq = sr * 0.45f;

    // Positive curve: HPF 20->100->150 Hz, 420 Hz cut up to -2 dB, 3.2 kHz boost up to +1.5 dB
    float hpf = (c_norm <= 0.5f)
        ? (20.0f * resona_powf(5.0f, c_norm * 2.0f))
        : (100.0f * resona_powf(1.5f, (c_norm - 0.5f) * 2.0f));
    if (hpf > nyq) hpf = nyq;

    const float cut = -2.0f * (c_norm * 2.0f < 1.0f ? c_norm * 2.0f : 1.0f);
    const float high = (c_norm <= 0.5f) ? 0.0f : (1.5f * ((c_norm - 0.5f) * 2.0f));

    if (!negative) {
        const float omega = 2.0f * RESONA_PI * hpf / sr;
        const float alpha = resona_sinf(omega) / (2.0f * 0.70710678f);
        const float cs = resona_cosf(omega);
        set_biquad(st.hpf1, (1.0f + cs) * 0.5f, -(1.0f + cs), (1.0f + cs) * 0.5f,
                            1.0f + alpha, -2.0f * cs, 1.0f - alpha);
        set_biquad(st.hpf2, (1.0f + cs) * 0.5f, -(1.0f + cs), (1.0f + cs) * 0.5f,
                            1.0f + alpha, -2.0f * cs, 1.0f - alpha);
        st.color_lpf.identity();
    } else {
        float lf = 20000.0f * resona_powf(0.1f, c_norm);
        if (lf > nyq) lf = nyq;
        const float lw = 2.0f * RESONA_PI * lf / sr;
        const float lc = resona_cosf(lw);
        const float la = resona_sinf(lw) / (2.0f * 0.70710678f);
        set_biquad(st.color_lpf, (1.0f - lc) * 0.5f, 1.0f - lc, (1.0f - lc) * 0.5f,
                                 1.0f + la, -2.0f * lc, 1.0f - la);

        float hf = 20.0f * resona_powf(30.0f, c_norm);
        if (hf > nyq) hf = nyq;
        const float hw = 2.0f * RESONA_PI * hf / sr;
        const float hc = resona_cosf(hw);
        const float ha = resona_sinf(hw) / (2.0f * 0.70710678f);
        set_biquad(st.hpf1, (1.0f + hc) * 0.5f, -(1.0f + hc), (1.0f + hc) * 0.5f,
                            1.0f + ha, -2.0f * hc, 1.0f - ha);
        set_biquad(st.hpf2, (1.0f + hc) * 0.5f, -(1.0f + hc), (1.0f + hc) * 0.5f,
                            1.0f + ha, -2.0f * hc, 1.0f - ha);
    }

    set_bell(st.color_lowmid, 420.0f, negative ? 0.0f : cut, 0.9f, sr);
    set_bell(st.color_high, 3200.0f, negative ? 0.0f : high, 0.9f, sr);
    st.color_update = signed_color;
}

static void apply_param(State &st, uint32_t idx, float val)
{
    switch (idx) {
    case P_COLOR:
        st.color_param = clampf(val, -100.0f, 100.0f);
        st.color_target = st.color_param;
        break;
    case P_DELAY:
        st.delay_param = clampf(val, 0.0f, 100.0f);
        st.delay_target = st.delay_param * 0.01f;
        break;
    case P_OUTPUT:
        st.output_db_param = clampf(val, -96.0f, 24.0f);
        st.output_gain_target = db_to_lin(st.output_db_param);
        break;
    case P_CAB_MODE: {
        st.cab_mode_param = clampf(val, 0.0f, 2.0f);
        const int cm = (int)(st.cab_mode_param + 0.5f);
        // CAB OFF: -5 dB safety trim
        // Rock / Straight: -5 dB safety + -5 dB IR trim = -10 dB
        // Vintage: -5 dB safety + -5 dB IR trim + -2 dB Vintage comp = -12 dB
        const float trim_db = (cm <= 0) ? -5.0f : (cm == 2 ? -12.0f : -10.0f);
        st.trim_gain = db_to_lin(trim_db);
        break;
    }
    case P_MUTE:
        st.mute_param = (val >= 0.5f) ? 1.0f : 0.0f;
        st.mute_gain_target = (val >= 0.5f) ? 0.0f : 1.0f;
        break;
    default:
        break;
    }
}

void reset(void *s)
{
    State &st = *static_cast<State *>(s);
    if (st.delay_in && st.delay_l && st.delay_r) {
        for (uint32_t i = 0u; i < kDelayCap; ++i) {
            st.delay_in[i] = 0;
            st.delay_l[i] = 0;
            st.delay_r[i] = 0;
        }
    }
    st.delay_wi = 0u;
    st.dly_phase = 0u;
    st.dly_dry_prev = 0.0f;
    st.dly_wet_hold = 0.0f;
    st.dly_wet_lp = 0.0f;
    st.delay_tone_n = 0.0f;
    st.delay_tone_l = 0.0f;
    st.delay_tone_r = 0.0f;

    st.color_smooth = st.color_target;
    st.color_update = -200.0f;
    st.delay_smooth = st.delay_target;
    st.output_gain = st.output_gain_target;
    st.mute_gain = st.mute_gain_target;

    st.hpf1.identity();         st.hpf1.clear();
    st.hpf2.identity();         st.hpf2.clear();
    st.color_lpf.identity();    st.color_lpf.clear();
    st.color_lowmid.identity(); st.color_lowmid.clear();
    st.color_high.identity();   st.color_high.clear();
}

void init(void *s, const resona_host *host)
{
    State &st = *static_cast<State *>(s);
    st.inbox = {};
    st.sample_rate = (host && host->sample_rate > 0u) ? (float)host->sample_rate : 48000.0f;
    st.delay_in = nullptr;
    st.delay_l = nullptr;
    st.delay_r = nullptr;
    if (host && host->struct_size >= (uint32_t)offsetof(resona_host, tools) && host->memory) {
        const resona_buffer *b = resona_buffer_find(host->memory, 1u);
        if (b && b->data && b->bytes >= kDelayBufBytes) {
            int16_t *base = static_cast<int16_t *>(b->data);
            st.delay_in = base;
            st.delay_l = base + kDelayCap;
            st.delay_r = base + kDelayCap * 2u;
        }
    }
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
    case P_COLOR:    return st.color_param;
    case P_DELAY:    return st.delay_param;
    case P_OUTPUT:   return st.output_db_param;
    case P_CAB_MODE: return st.cab_mode_param;
    case P_MUTE:     return st.mute_param;
    default:         return 0.0f;
    }
}

void process(void *s, const float *const *inputs, float *const *outputs, uint32_t frames)
{
    State &st = *static_cast<State *>(s);
    const float *in = inputs[0];
    float *out = outputs[0];

    float vals[12];
    const uint32_t pending = resona_parameter_consume(&st.inbox, vals);
    for (uint32_t i = 0u; i < P_COUNT; ++i) {
        if (pending & (1u << i)) {
            apply_param(st, i, vals[i]);
        }
    }

    // 1. Copy / clamp input & smooth COLOR once per sample
    for (uint32_t i = 0u; i < frames; ++i) {
        st.color_smooth += 0.0025f * (st.color_target - st.color_smooth);
        out[i] = clampf(in[i], -8.0f, 8.0f);
    }

    // 2. Apply COLOR EQ (hard OFF when |color| <= 0.05%)
    if (resona_fabsf(st.color_smooth) > 0.05f) {
        if (st.color_update < -150.0f || resona_fabsf(st.color_smooth - st.color_update) > 0.15f) {
            update_color_coeffs(st, st.color_smooth);
        }
        const bool neg = st.color_smooth < 0.0f;
        for (uint32_t i = 0u; i < frames; ++i) {
            float v = st.hpf1.process(out[i]);
            v = st.hpf2.process(v);
            if (neg) {
                v = st.color_lpf.process(v);
            }
            v = st.color_lowmid.process(v);
            out[i] = clampf(st.color_high.process(v), -8.0f, 8.0f);
        }
    } else if (st.color_update > -150.0f) {
        st.hpf1.clear();
        st.hpf2.clear();
        st.color_lpf.clear();
        st.color_lowmid.clear();
        st.color_high.clear();
        st.color_update = -200.0f;
    }

    // 3. 1-knob Analog-style Delay + Safety Trim + Output Gain + Mute
    const float sr = st.sample_rate;
    const float dly_target = st.delay_target;

    // Precompute block-rate delay curve coeffs for low CPU load
    const float a_blk = clampf(st.delay_smooth + 0.0025f * (float)frames * (dly_target - st.delay_smooth), 0.0f, 1.0f);
    const float time_sec = 0.250f + 0.400f * resona_powf(a_blk, 1.25f);
    uint32_t norm_dly = (uint32_t)(time_sec * sr * 0.5f);
    uint32_t ping_dly = (uint32_t)(time_sec * 0.70f * sr * 0.5f);
    if (norm_dly < 1u) norm_dly = 1u;
    if (norm_dly > kDelayCap - 2u) norm_dly = kDelayCap - 2u;
    if (ping_dly < 1u) ping_dly = 1u;
    if (ping_dly > kDelayCap - 2u) ping_dly = kDelayCap - 2u;
    const float tone_coeff = 1.0f - resona_expf(-2.0f * RESONA_PI * (4200.0f - 2400.0f * a_blk) / (sr * 0.5f));

    // Delay=0 の高速パス: ディレイ演算を行わず、バッファには無音を書き込むだけ
    if (dly_target <= 0.0001f && st.delay_smooth <= 0.0001f && st.delay_in && st.delay_l && st.delay_r) {
        uint32_t wi = st.delay_wi;
        for (uint32_t i = 0u; i < frames; ++i) {
            st.output_gain += 0.0025f * (st.output_gain_target - st.output_gain);
            st.mute_gain += 0.01f * (st.mute_gain_target - st.mute_gain);
            st.delay_in[wi] = 0;
            st.delay_l[wi] = 0;
            st.delay_r[wi] = 0;
            wi = (wi + 1u) & kDelayMask;
            out[i] = clampf(out[i] * st.trim_gain * st.output_gain * st.mute_gain, -8.0f, 8.0f);
        }
        st.delay_wi = wi;
        st.delay_tone_l = st.delay_tone_r = st.delay_tone_n = 0.0f;
        return;
    }

    for (uint32_t i = 0u; i < frames; ++i) {
        st.delay_smooth += 0.0025f * (dly_target - st.delay_smooth);
        st.output_gain += 0.0025f * (st.output_gain_target - st.output_gain);
        st.mute_gain += 0.01f * (st.mute_gain_target - st.mute_gain);

        const float a = clampf(st.delay_smooth, 0.0f, 1.0f);
        const float dry = out[i];
        float wet = 0.0f;

        if (st.delay_in && st.delay_l && st.delay_r) {
            // 2サンプルに1回だけディレイラインを進める（入力は2点平均でエイリアス抑制）
            if (st.dly_phase == 0u) {
                st.dly_dry_prev = dry;
                st.dly_phase = 1u;
            } else {
                st.dly_phase = 0u;
                const float dry_h = 0.5f * (st.dly_dry_prev + dry);
                const uint32_t wi = st.delay_wi;
                const uint32_t ri_n = (wi - norm_dly) & kDelayMask;
                const uint32_t ri_p = (wi - ping_dly) & kDelayMask;

                const float normal = dly_dec(st.delay_in[ri_n]);
                const float ping_l = dly_dec(st.delay_l[ri_p]);
                const float ping_r = dly_dec(st.delay_r[ri_p]);

                const float fb = (a <= 0.0001f) ? 0.0f : (0.18f + 0.37f * a);
                st.delay_tone_l = flush_denorm(st.delay_tone_l + tone_coeff * (ping_l - st.delay_tone_l));
                st.delay_tone_r = flush_denorm(st.delay_tone_r + tone_coeff * (ping_r - st.delay_tone_r));
                st.delay_tone_n = flush_denorm(st.delay_tone_n + tone_coeff * (normal - st.delay_tone_n));

                st.delay_in[wi] = dly_enc(dry_h + st.delay_tone_n * fb);
                st.delay_l[wi]  = dly_enc(dry_h + st.delay_tone_r * fb);
                st.delay_r[wi]  = dly_enc(st.delay_tone_l * fb);
                st.delay_wi = (wi + 1u) & kDelayMask;

                const float wet_amt = (dly_target <= 0.0001f) ? 0.0f : (0.36f * a);
                st.dly_wet_hold = wet_amt * (0.5f * normal + 0.25f * (ping_l + ping_r));
            }
            // ゼロ次ホールドのイメージを抑える 1 極 LPF（約 7 kHz）
            st.dly_wet_lp = flush_denorm(st.dly_wet_lp + 0.60f * (st.dly_wet_hold - st.dly_wet_lp));
            wet = st.dly_wet_lp;
        }

        const float final_v = (dry + wet) * st.trim_gain * st.output_gain * st.mute_gain;
        out[i] = clampf(final_v, -8.0f, 8.0f);
    }
}

const resona_module kModule = {
    RESONA_MODULE_ABI, sizeof(resona_module),
    "org.nslab.liteamp-post", "LiteAmp Post", "1.0.0",
    RESONA_LAYOUT_MONO, RESONA_RATE_48000,
    sizeof(State), P_COUNT, kParams, nullptr,
    init, reset, set_param, process, nullptr, nullptr, get_param,
    nullptr, &kMemProfile, RESONA_MEMORY_FAST, nullptr
};

}  // namespace

extern "C" RESONA_EXPORT const resona_module *resona_module_get(void)
{
    return &kModule;
}









