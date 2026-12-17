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
    P_EQ_ENABLE, P_LOW_HZ, P_LOW_DB, P_HIGH_HZ, P_HIGH_DB,
    P_PEAK1_HZ, P_PEAK1_DB, P_PEAK1_Q,
    P_PEAK2_HZ, P_PEAK2_DB, P_PEAK2_Q,
    P_MATCH_CHANNEL, P_MATCH_COMMAND,
    P_COUNT
};

const resona_param kParams[P_COUNT] = {
    {"COLOR",    -100.0f, 100.0f, 0.0f, "%"},
    {"DELAY",       0.0f, 100.0f, 0.0f, "%"},
    {"OUTPUT",    -96.0f,  24.0f, 0.0f, "dB"},
    {"CAB MODE",    0.0f,   2.0f, 1.0f, ""},
    {"MUTE",        0.0f,   1.0f, 0.0f, ""},
    {"EQ ENABLE", 0, 1, 0, ""},
    {"LOW HZ", 20, 500, 120, "Hz"},
    {"LOW DB", -12, 12, 0, "dB"},
    {"HIGH HZ", 1000, 16000, 4000, "Hz"},
    {"HIGH DB", -12, 12, 0, "dB"},
    {"PEAK1 HZ", 40, 12000, 350, "Hz"},
    {"PEAK1 DB", -12, 12, 0, "dB"},
    {"PEAK1 Q", 0.3f, 8, 1, ""},
    {"PEAK2 HZ", 40, 12000, 1800, "Hz"},
    {"PEAK2 DB", -12, 12, 0, "dB"},
    {"PEAK2 Q", 0.3f, 8, 1, ""},
    {"MATCH CH", 0, 1, 0, ""},
    {"MATCH CMD", 0, 6, 0, ""},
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

static constexpr uint32_t kDelayCap = 8192u;  // 12 kHz at 48 kHz host rate, 682 ms
static constexpr uint32_t kDelayMask = kDelayCap - 1u;
static constexpr uint32_t kDelayBufBytes = kDelayCap * 3u * sizeof(int16_t);

// Each lane uses three int16 histories, with headroom up to ±4.
static inline int16_t dly_enc(float x)
{
    float v = x * 8192.0f;
    if (v > 32767.0f) v = 32767.0f;
    if (v < -32768.0f) v = -32768.0f;
    return (int16_t)v;
}
static inline float dly_dec(int16_t v) { return (float)v * (1.0f / 8192.0f); }

static const resona_buffer_request kBufferReqs[1] = {
    {1u, RESONA_MEMORY_PSRAM, 2 * kDelayBufBytes, 128u}
};

static const resona_memory_profile kMemProfile = {
    RESONA_MEMORY_VERSION, sizeof(resona_memory_profile), 1u, kBufferReqs
};

struct DelayLane {
    int16_t *input, *left, *right;
    uint32_t wi, phase, remaining;
    float dry_prev, wet_hold, wet_lp, tone_n, tone_l, tone_r, smooth, target, tail_gain;
};
struct State {
    DelayLane lanes[2];
    int active_lane;
    resona_parameter_inbox inbox[2];
    float params[P_COUNT];
    Biquad eq[4], eq_target[4];
    float eq_mix;
    bool eq_dirty;
    int match_record;
    double match_energy[2];
    uint32_t match_samples[2];
    float match_db[2], match_gain, sample_rate;
    float color_param, delay_param, output_db_param, cab_mode_param, mute_param;
    float color_target, delay_target, output_gain_target, trim_gain, mute_gain_target;
    float color_smooth, color_update, output_gain, mute_gain;
    // COLOR filters & input protection (10 Hz DC blocker + 18 kHz Nyquist LPF)
    float dc_r, dc_x, dc_y;
    Biquad nyq_lpf;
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

static void set_shelf(Biquad &f, float freq, float db, float sr, bool high)
{
    const float a = resona_db_to_lin(db * 0.5f);
    const float w = 2.0f * RESONA_PI * freq / sr;
    const float c = resona_cosf(w);
    const float t = resona_sinf(w) * resona_sqrtf(2.0f * a);
    if (high) {
        set_biquad(f, a*((a+1)+(a-1)*c+t), -2*a*((a-1)+(a+1)*c),
                   a*((a+1)+(a-1)*c-t), (a+1)-(a-1)*c+t,
                   2*((a-1)-(a+1)*c), (a+1)-(a-1)*c-t);
    } else {
        set_biquad(f, a*((a+1)-(a-1)*c+t), 2*a*((a-1)-(a+1)*c),
                   a*((a+1)-(a-1)*c-t), (a+1)+(a-1)*c+t,
                   -2*((a-1)+(a+1)*c), (a+1)+(a-1)*c-t);
    }
}

static void update_eq(State &st)
{
    const float sr = st.sample_rate;
    const float limit = sr * 0.45f;
    auto freq = [&](uint32_t i) { return st.params[i] < limit ? st.params[i] : limit; };
    set_shelf(st.eq_target[0], freq(P_LOW_HZ), st.params[P_LOW_DB], sr, false);
    set_shelf(st.eq_target[1], freq(P_HIGH_HZ), st.params[P_HIGH_DB], sr, true);
    set_bell(st.eq_target[2], freq(P_PEAK1_HZ), st.params[P_PEAK1_DB], st.params[P_PEAK1_Q], sr);
    set_bell(st.eq_target[3], freq(P_PEAK2_HZ), st.params[P_PEAK2_DB], st.params[P_PEAK2_Q], sr);
    st.eq_dirty = false;
}

static void apply_param(State &st, uint32_t idx, float val)
{
    if (idx >= P_COUNT) return;
    val = clampf(val, kParams[idx].min, kParams[idx].max);
    st.params[idx] = val;
    if (idx == P_MATCH_CHANNEL) {
        int ch = val >= 0.5f ? 1 : 0;
        if (ch != st.active_lane) {
            st.lanes[st.active_lane].tail_gain = st.trim_gain * st.output_gain * st.match_gain;
            st.active_lane = ch;
        }
    }
    if (idx >= P_EQ_ENABLE && idx <= P_PEAK2_Q) st.eq_dirty = true;
    if (idx == P_MATCH_COMMAND) {
        const int cmd = (int)(val + 0.5f);
        if (cmd == 0 || cmd == 5) st.match_record = -1;
        if (cmd == 1) {
            st.match_db[0] = st.match_db[1] = 0.0f;
            st.match_energy[0] = st.match_energy[1] = 0.0;
            st.match_samples[0] = st.match_samples[1] = 0u;
            st.match_record = 0;
        }
        if (cmd == 2) {
            st.match_record = 1;
            st.match_energy[1] = 0.0;
            st.match_samples[1] = 0u;
        }
        if (cmd == 3 || cmd == 6) {
            st.match_record = -1;
            const uint32_t minimum = (uint32_t)(st.sample_rate * 0.3f);
            if (st.match_samples[0] >= minimum && st.match_samples[1] >= minimum &&
                st.match_energy[0] > 1.0e-18 && st.match_energy[1] > 1.0e-18) {
                const float ratio = (float)((st.match_energy[0] / st.match_samples[0]) /
                                            (st.match_energy[1] / st.match_samples[1]));
                const float diff = 3.01029996f * resona_log2f(ratio);
                if (cmd == 3) {
                    // A 基準で B を調整
                    st.match_db[0] = 0.0f;
                    st.match_db[1] = clampf(diff, -24.0f, 24.0f);
                } else {
                    // B 基準で A を調整
                    st.match_db[0] = clampf(-diff, -24.0f, 24.0f);
                    st.match_db[1] = 0.0f;
                }
            }
        }
        if (cmd == 4) {
            st.match_record = -1;
            st.match_db[0] = st.match_db[1] = 0.0f;
            st.match_samples[0] = st.match_samples[1] = 0u;
            st.match_energy[0] = st.match_energy[1] = 0.0;
        }
    }
    switch (idx) {
    case P_COLOR:
        st.color_param = clampf(val, -100.0f, 100.0f);
        st.color_target = st.color_param;
        break;
    case P_DELAY:
        st.delay_param = clampf(val, 0.0f, 100.0f);
        st.delay_target = st.delay_param * 0.01f;
        st.lanes[st.active_lane].target = st.delay_target;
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
    for (int ch = 0; ch < 2; ++ch) {
        DelayLane &d = st.lanes[ch];
        if (d.input) for (uint32_t i = 0; i < kDelayCap; ++i)
            d.input[i] = d.left[i] = d.right[i] = 0;
        d.wi = d.phase = d.remaining = 0;
        d.dry_prev = d.wet_hold = d.wet_lp = 0;
        d.tone_n = d.tone_l = d.tone_r = d.smooth = d.target = d.tail_gain = 0;
    }
    st.active_lane = st.params[P_MATCH_CHANNEL] >= 0.5f ? 1 : 0;
    st.lanes[st.active_lane].smooth = st.lanes[st.active_lane].target = st.delay_target;
    st.match_record = -1;
    st.match_energy[0] = st.match_energy[1] = 0;
    st.match_samples[0] = st.match_samples[1] = 0;
    st.match_db[0] = st.match_db[1] = 0;
    st.match_gain = 1;
    st.eq_mix = st.params[P_EQ_ENABLE] >= 0.5f ? 1.0f : 0.0f;
    update_eq(st);
    for (int j = 0; j < 4; ++j) {
        st.eq[j] = st.eq_target[j];
        st.eq[j].clear();
    }
    st.color_smooth = st.color_target;
    st.color_update = -200.0f;
    st.output_gain = st.output_gain_target;
    st.mute_gain = st.mute_gain_target;

    st.dc_x = 0.0f;
    st.dc_y = 0.0f;
    st.nyq_lpf.clear();

    st.hpf1.identity();         st.hpf1.clear();
    st.hpf2.identity();         st.hpf2.clear();
    st.color_lpf.identity();    st.color_lpf.clear();
    st.color_lowmid.identity(); st.color_lowmid.clear();
    st.color_high.identity();   st.color_high.clear();
}

void init(void *s, const resona_host *host)
{
    State &st = *static_cast<State *>(s);
    st.inbox[0] = {};
    st.inbox[1] = {};
    st.sample_rate = (host && host->sample_rate > 0u) ? (float)host->sample_rate : 48000.0f;
    st.dc_r = 1.0f - (2.0f * RESONA_PI * 10.0f / st.sample_rate);
    {
        float lpf_f = 18000.0f;
        const float safe_nyq = st.sample_rate * 0.45f;
        if (lpf_f > safe_nyq) lpf_f = safe_nyq;
        const float lw = 2.0f * RESONA_PI * lpf_f / st.sample_rate;
        const float lc = resona_cosf(lw);
        const float la = resona_sinf(lw) / (2.0f * 0.70710678f);
        set_biquad(st.nyq_lpf, (1.0f - lc) * 0.5f, 1.0f - lc, (1.0f - lc) * 0.5f,
                   1.0f + la, -2.0f * lc, 1.0f - la);
    }
    for (int ch = 0; ch < 2; ++ch)
        st.lanes[ch].input = st.lanes[ch].left = st.lanes[ch].right = nullptr;
    if (host && host->struct_size >= (uint32_t)offsetof(resona_host, tools) && host->memory) {
        const resona_buffer *b = resona_buffer_find(host->memory, 1u);
        if (b && b->data && b->bytes >= 2 * kDelayBufBytes) {
            for (int ch = 0; ch < 2; ++ch) {
                st.lanes[ch].input = static_cast<int16_t *>(b->data) + ch * kDelayCap * 3;
                st.lanes[ch].left = st.lanes[ch].input + kDelayCap;
                st.lanes[ch].right = st.lanes[ch].left + kDelayCap;
            }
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
        resona_parameter_publish(&st.inbox[index / 12u], index % 12u, value);
    }
}

float get_param(const void *s, uint32_t index)
{
    const State &st = *static_cast<const State *>(s);
    if (index >= P_EQ_ENABLE && index < P_COUNT) return st.params[index];
    switch (index) {
    case P_COLOR:    return st.color_param;
    case P_DELAY:    return st.delay_param;
    case P_OUTPUT:   return st.output_db_param;
    case P_CAB_MODE: return st.cab_mode_param;
    case P_MUTE:     return st.mute_param;
    default:         return 0.0f;
    }
}

// 演奏検出ゲートはトリム・出力ゲイン適用前の raw_energy (-70 dBFS 相当) で判定し、
// 音量差比較用の実効エネルギーは出力ゲイン・Cabトリム適用後の energy (mute/match 前) を積算する。
static void finish_match(State &st, uint32_t frames, float raw_energy, double energy)
{
    const int channel = st.params[P_MATCH_CHANNEL] >= 0.5f ? 1 : 0;
    if (st.match_record == channel) {
        const uint32_t limit = (uint32_t)(st.sample_rate * 30.0f);
        if (frames && st.match_samples[st.match_record] < limit &&
            raw_energy >= (float)frames * 1.0e-7f && energy > 0.0) {
            st.match_energy[st.match_record] += energy;
            st.match_samples[st.match_record] += frames;
        }
    }
}

void process(void *s, const float *const *inputs, float *const *outputs, uint32_t frames)
{
    State &st = *static_cast<State *>(s);
    const float *in = inputs[0];
    float *out = outputs[0];

    float vals[2][12];
    uint32_t pending[2];
    for (uint32_t bank = 0; bank < 2; ++bank)
        pending[bank] = resona_parameter_consume(&st.inbox[bank], vals[bank]);
    // Route channel changes before applying the incoming tone's parameters.
    if (pending[1] & (1u << (P_MATCH_CHANNEL % 12)))
        apply_param(st, P_MATCH_CHANNEL, vals[1][P_MATCH_CHANNEL % 12]);
    for (uint32_t bank = 0; bank < 2; ++bank)
        for (uint32_t i = 0; i < 12 && bank * 12 + i < P_COUNT; ++i)
            if ((pending[bank] & (1u << i)) && bank * 12 + i != P_MATCH_CHANNEL)
                apply_param(st, bank * 12 + i, vals[bank][i]);

    // 1. Copy / clamp input, remove NAM DC offset (10 Hz HPF) & Nyquist limit-cycle (18 kHz LPF), smooth COLOR
    const float dc_g = 0.5f * (1.0f + st.dc_r);
    for (uint32_t i = 0u; i < frames; ++i) {
        st.color_smooth += 0.0025f * (st.color_target - st.color_smooth);
        const float x = clampf(in[i], -8.0f, 8.0f);
        const float dc_y = flush_denorm(dc_g * (x - st.dc_x) + st.dc_r * st.dc_y);
        st.dc_x = x;
        st.dc_y = dc_y;
        out[i] = clampf(st.nyq_lpf.process(dc_y), -8.0f, 8.0f);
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

    if (st.eq_dirty) update_eq(st);
    const float eq_on = st.params[P_EQ_ENABLE] >= 0.5f ? 1.0f : 0.0f;
    if (eq_on > 0 || st.eq_mix > 0.0001f) {
        const float blend = 1.0f - resona_expf(-(float)frames / (0.025f * st.sample_rate));
        for (int j = 0; j < 4; ++j) {
            Biquad &f = st.eq[j];
            const Biquad &t = st.eq_target[j];
            f.b0 += blend * (t.b0-f.b0); f.b1 += blend * (t.b1-f.b1);
            f.b2 += blend * (t.b2-f.b2); f.a1 += blend * (t.a1-f.a1);
            f.a2 += blend * (t.a2-f.a2);
        }
        const float mix_step = 1.0f - resona_expf(-1.0f / (0.008f * st.sample_rate));
        for (uint32_t i = 0; i < frames; ++i) {
            st.eq_mix += mix_step * (eq_on - st.eq_mix);
            float v = out[i];
            for (int j = 0; j < 4; ++j) v = st.eq[j].process(v);
            out[i] += st.eq_mix * (v - out[i]);
        }
    } else if (st.eq_mix != 0) {
        st.eq_mix = 0;
        for (int j = 0; j < 4; ++j) st.eq[j].clear();
    }

    const bool capture = st.match_record == st.active_lane;
    const float match_target = db_to_lin(st.match_db[st.active_lane]);
    const float match_step = 1.0f - resona_expf(-1.0f / (0.025f * st.sample_rate));
    float raw_energy = 0.0f;
    double capture_energy = 0.0;
    uint32_t norm[2], ping[2];
    float tone[2];
    for (int ch = 0; ch < 2; ++ch) {
        DelayLane &d = st.lanes[ch];
        if (!d.input || (!d.remaining && d.target <= 0.0001f && d.smooth <= 0.0001f)) {
            norm[ch] = ping[ch] = 1;
            tone[ch] = 0;
            continue;
        }
        float a = clampf(ch == st.active_lane ? d.smooth + 0.0025f * frames * (d.target - d.smooth) : d.smooth, 0, 1);
        float sec = 0.250f + 0.400f * resona_powf(a, 1.25f);
        norm[ch] = (uint32_t)clampf(sec * st.sample_rate * 0.25f, 1, kDelayCap - 2);
        ping[ch] = (uint32_t)clampf(sec * 0.7f * st.sample_rate * 0.25f, 1, kDelayCap - 2);
        tone[ch] = 1 - resona_expf(-2 * RESONA_PI * (4200 - 2400*a) / (st.sample_rate * 0.25f));
    }
    for (uint32_t i = 0; i < frames; ++i) {
        float dry = out[i], wet = 0, tail = 0;
        for (int ch = 0; ch < 2; ++ch) {
            DelayLane &d = st.lanes[ch];
            bool active = ch == st.active_lane;
            if (!d.input || (!d.remaining && (!active || (d.target <= 0.0001f && d.smooth <= 0.0001f)))) continue;
            if (active) d.smooth += 0.0025f * (d.target - d.smooth);
            float a = clampf(d.smooth, 0, 1);
            if (active && (d.target > 0.0001f || a > 0.0001f))
                d.remaining = (uint32_t)(st.sample_rate * 12) + 4 * kDelayCap;
            bool draining = !active || (d.target <= 0.0001f && a <= 0.0001f);
            bool clearing = draining && d.remaining <= 4 * kDelayCap;
            if (draining && d.remaining) --d.remaining;
            float sample = active && d.target > 0.0001f ? dry : 0;
            d.dry_prev += sample;
            if (++d.phase < 4) {
                // Accumulate four samples before advancing the delay.
            } else {
                d.phase = 0;
                float x = 0.25f * d.dry_prev;
                d.dry_prev = 0;
                uint32_t wi = d.wi, rn = (wi - norm[ch]) & kDelayMask, rp = (wi - ping[ch]) & kDelayMask;
                float n = dly_dec(d.input[rn]), l = dly_dec(d.left[rp]), r = dly_dec(d.right[rp]);
                float fb = a <= 0.0001f ? 0 : 0.18f + 0.37f*a;
                d.tone_l = flush_denorm(d.tone_l + tone[ch]*(l-d.tone_l));
                d.tone_r = flush_denorm(d.tone_r + tone[ch]*(r-d.tone_r));
                d.tone_n = flush_denorm(d.tone_n + tone[ch]*(n-d.tone_n));
                d.input[wi] = clearing ? 0 : dly_enc(x + d.tone_n*fb);
                d.left[wi] = clearing ? 0 : dly_enc(x + d.tone_r*fb);
                d.right[wi] = clearing ? 0 : dly_enc(d.tone_l*fb);
                d.wi = (wi+1) & kDelayMask;
                d.wet_hold = 0.36f*a*(0.5f*n + 0.25f*(l+r));
            }
            d.wet_lp = flush_denorm(d.wet_lp + 0.60f*(d.wet_hold-d.wet_lp));
            if (active) wet = d.wet_lp; else tail = d.wet_lp * d.tail_gain;
        }
        st.output_gain += 0.0025f*(st.output_gain_target-st.output_gain);
        st.mute_gain += 0.01f*(st.mute_gain_target-st.mute_gain);
        st.match_gain += match_step * (match_target - st.match_gain);
        float gain = st.trim_gain * st.output_gain;
        float raw = clampf(dry + wet, -8.0f, 8.0f);
        if (capture) {
            float v = clampf(raw * gain, -8.0f, 8.0f);
            raw_energy += raw * raw;
            capture_energy += (double)v * (double)v;
        }
        out[i] = clampf((raw * gain * st.match_gain + tail) * st.mute_gain, -8, 8);
    }
    finish_match(st, frames, raw_energy, capture_energy);
}

const resona_module kModule = {
    RESONA_MODULE_ABI, sizeof(resona_module),
    "org.nslab.liteamp-box.fx.post", "LiteAmp Post", "1.1.0",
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









