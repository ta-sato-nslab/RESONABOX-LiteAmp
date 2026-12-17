#include "../src/main.cpp"

int main()
{
    State st = {};
    init(&st, nullptr);
    float input[480], output[480];
    // 1 kHz audio-band sine wave passes through flat after initial 10 Hz HPF settle.
    for (int i = 0; i < 480; ++i) input[i] = 0.2f * resona_sinf(2.0f * RESONA_PI * 1000.0f * (float)i / 48000.0f);
    const float *inputs[] = {input};
    float *outputs[] = {output};
    for (int b = 0; b < 6; ++b) process(&st, inputs, outputs, 480);
    double in_sq = 0.0, out_sq = 0.0;
    for (int i = 0; i < 480; ++i) {
        const float expected = input[i] * st.trim_gain;
        in_sq += (double)expected * expected;
        out_sq += (double)output[i] * output[i];
    }
    if (resona_fabsf((float)in_sq - (float)out_sq) > 5e-4f) return 4;
    // Exercise the second inbox bank through the public setter.
    set_param(&st, P_PEAK2_DB, 3);
    process(&st, inputs, outputs, 480);
    if (get_param(&st, P_PEAK2_DB) != 3) return 5;
    apply_param(st, P_EQ_ENABLE, 1);
    apply_param(st, P_LOW_DB, 6);
    update_eq(st);
    // A low shelf should approach +6 dB at DC.
    const Biquad &f = st.eq_target[0];
    const float dc = (f.b0 + f.b1 + f.b2) / (1 + f.a1 + f.a2);
    if (dc < 1.95f || dc > 2.05f) return 1;
    apply_param(st, P_EQ_ENABLE, 0);
    apply_param(st, P_MUTE, 1);
    reset(&st);
    apply_param(st, P_MATCH_COMMAND, 1);
    for (int i = 0; i < 480; ++i) input[i] = 0.2f * resona_sinf(2.0f * RESONA_PI * 1000.0f * (float)i / 48000.0f);
    for (int i = 0; i < 31; ++i) process(&st, inputs, outputs, 480);
    for (int i = 0; i < 480; ++i) if (output[i] != 0) return 7;
    if (st.match_samples[0] < 14400) return 8;
    apply_param(st, P_MATCH_COMMAND, 5);
    apply_param(st, P_MATCH_CHANNEL, 1);
    apply_param(st, P_MATCH_COMMAND, 2);
    for (int i = 0; i < 480; ++i) input[i] = 0.1f * resona_sinf(2.0f * RESONA_PI * 1000.0f * (float)i / 48000.0f);
    for (int i = 0; i < 31; ++i) process(&st, inputs, outputs, 480);
    apply_param(st, P_MATCH_COMMAND, 3);
    if (st.match_db[0] != 0 || st.match_db[1] < 5.9f || st.match_db[1] > 6.1f) return 2;
    apply_param(st, P_MATCH_COMMAND, 6);
    if (st.match_db[1] != 0 || st.match_db[0] < -6.1f || st.match_db[0] > -5.9f) return 12;
    apply_param(st, P_MATCH_COMMAND, 4);
    if (st.match_db[0] != 0 || st.match_db[1] != 0) return 3;
    apply_param(st, P_MATCH_COMMAND, 1);
    apply_param(st, P_MATCH_COMMAND, 3);
    if (st.match_db[0] != 0 || st.match_db[1] != 0) return 6;
    // Independent A/B delay histories. Switching to a dry B leaves A's echo.
    static int16_t memory[2][kDelayCap * 3] = {};
    State trail = {};
    init(&trail, nullptr);
    for (int ch = 0; ch < 2; ++ch) {
        trail.lanes[ch].input = memory[ch];
        trail.lanes[ch].left = trail.lanes[ch].input + kDelayCap;
        trail.lanes[ch].right = trail.lanes[ch].left + kDelayCap;
    }
    reset(&trail);
    apply_param(trail, P_DELAY, 100);
    reset(&trail);
    for (int i = 0; i < 480; ++i) input[i] = 0;
    input[0] = 1;
    process(&trail, inputs, outputs, 480);
    set_param(&trail, P_DELAY, 0);
    set_param(&trail, P_MATCH_CHANNEL, 1);
    set_param(&trail, P_OUTPUT, -96);
    static float recorded[100][480];
    float peak = 0;
    for (int block = 0; block < 100; ++block) {
        for (int i = 0; i < 480; ++i) input[i] = 0;
        if (block == 0) input[0] = 0.5f;
        if (block > 20 && block <= 80) for (int i = 0; i < 480; ++i) input[i] = 0.5f;
        process(&trail, inputs, outputs, 480);
        for (int i = 0; i < 480; ++i) recorded[block][i] = output[i];
        if (block > 10) for (int i = 0; i < 480; ++i)
            if (resona_fabsf(output[i]) > peak) peak = resona_fabsf(output[i]);
    }
    if (peak < 0.001f) return 9;
    // Compare with a silent B to ensure its dry impulse never enters A's history.
    static int16_t reference_memory[2][kDelayCap * 3] = {};
    State reference = {};
    init(&reference, nullptr);
    for (int ch = 0; ch < 2; ++ch) {
        reference.lanes[ch].input = reference_memory[ch];
        reference.lanes[ch].left = reference.lanes[ch].input + kDelayCap;
        reference.lanes[ch].right = reference.lanes[ch].left + kDelayCap;
    }
    apply_param(reference, P_DELAY, 100);
    reset(&reference);
    for (int i = 0; i < 480; ++i) input[i] = 0;
    input[0] = 1;
    process(&reference, inputs, outputs, 480);
    set_param(&reference, P_DELAY, 0);
    set_param(&reference, P_MATCH_CHANNEL, 1);
    set_param(&reference, P_OUTPUT, -96);
    float reference_output[480];
    float *reference_outputs[] = {reference_output};
    for (int block = 0; block < 100; ++block) {
        for (int i = 0; i < 480; ++i) input[i] = 0;
        process(&reference, inputs, reference_outputs, 480);
        if (block > 12 && block <= 80)
            for (int i = 0; i < 480; ++i)
                if (resona_fabsf(reference_output[i] - recorded[block][i]) > 1e-6f) return 11;
        if (block == 80) apply_param(reference, P_MUTE, 1);
        if (block > 90)
            for (int i = 0; i < 480; ++i)
                if (resona_fabsf(reference_output[i]) > 1e-8f) return 10;
    }

    // Input protection: steady DC offset (NAM idle bias) and 24 kHz Nyquist oscillation are suppressed.
    State prot = {};
    init(&prot, nullptr);
    apply_param(prot, P_OUTPUT, 24.0f);
    for (int i = 0; i < 480; ++i) input[i] = 0.2f;
    for (int b = 0; b < 50; ++b) process(&prot, inputs, outputs, 480);  // 0.5 s DC settle
    for (int i = 0; i < 480; ++i) {
        if (resona_fabsf(output[i]) > 1e-3f) return 13;
    }
    reset(&prot);
    for (int i = 0; i < 480; ++i) input[i] = (i & 1) ? 0.2f : -0.2f;
    for (int b = 0; b < 50; ++b) process(&prot, inputs, outputs, 480);  // settle 10 Hz HPF start edge
    for (int i = 0; i < 480; ++i) {
        if (resona_fabsf(output[i]) > 1e-4f) return 14;
    }

    // 小音量チャンネル (Vintage -12 dB + OUTPUT -20 dB) の計測・±24 dB クランプ・StartA リセット検証
    State gm = {};
    init(&gm, nullptr);
    apply_param(gm, P_CAB_MODE, 2.0f);
    apply_param(gm, P_OUTPUT, 0.0f);
    reset(&gm);
    for (int i = 0; i < 480; ++i) input[i] = 0.2f * resona_sinf(2.0f * RESONA_PI * 1000.0f * (float)i / 48000.0f);
    apply_param(gm, P_MATCH_CHANNEL, 0.0f);
    for (int b = 0; b < 6; ++b) process(&gm, inputs, outputs, 480);
    apply_param(gm, P_MATCH_COMMAND, 1.0f);
    for (int b = 0; b < 36; ++b) process(&gm, inputs, outputs, 480);
    apply_param(gm, P_MATCH_COMMAND, 5.0f);
    apply_param(gm, P_MATCH_CHANNEL, 1.0f);
    apply_param(gm, P_OUTPUT, -20.0f);
    for (int b = 0; b < 6; ++b) process(&gm, inputs, outputs, 480);
    apply_param(gm, P_MATCH_COMMAND, 2.0f);
    for (int b = 0; b < 36; ++b) process(&gm, inputs, outputs, 480);
    if (gm.match_samples[1] < 14400u) return 15;
    apply_param(gm, P_MATCH_COMMAND, 3.0f);
    if (gm.match_db[1] < 19.5f || gm.match_db[1] > 20.5f) return 16;

    // StartA 送信時に既存の match_db が 0 にクリアされること
    apply_param(gm, P_MATCH_CHANNEL, 0.0f);
    apply_param(gm, P_MATCH_COMMAND, 1.0f);
    if (gm.match_db[0] != 0.0f || gm.match_db[1] != 0.0f) return 17;

    // 30 dB 差の入力で +24.0 dB / -24.0 dB にクランプされること
    apply_param(gm, P_OUTPUT, 0.0f);
    for (int b = 0; b < 6; ++b) process(&gm, inputs, outputs, 480);
    apply_param(gm, P_MATCH_COMMAND, 1.0f);
    for (int b = 0; b < 36; ++b) process(&gm, inputs, outputs, 480);
    apply_param(gm, P_MATCH_COMMAND, 5.0f);
    apply_param(gm, P_MATCH_CHANNEL, 1.0f);
    apply_param(gm, P_OUTPUT, -30.0f);
    for (int b = 0; b < 6; ++b) process(&gm, inputs, outputs, 480);
    apply_param(gm, P_MATCH_COMMAND, 2.0f);
    for (int b = 0; b < 36; ++b) process(&gm, inputs, outputs, 480);
    apply_param(gm, P_MATCH_COMMAND, 3.0f);
    if (gm.match_db[1] < 23.9f || gm.match_db[1] > 24.1f) return 18;
    apply_param(gm, P_MATCH_COMMAND, 6.0f);
    if (gm.match_db[0] < -24.1f || gm.match_db[0] > -23.9f) return 19;
    return 0;
}

