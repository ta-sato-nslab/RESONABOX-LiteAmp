#include <cassert>
#include <cmath>
#include "../src/main.cpp"

int main()
{
    State st{};
    init(&st, nullptr);
    float input[576], output[576];
    for (float &v : input) v = 0.5f;
    const float *inputs[] = {input};
    float *outputs[] = {output};

    // Conflicting pre controls must have no effect in fader mode.
    set_param(&st, P_GATE, 80.0f);
    set_param(&st, P_INPUT, 12.0f);
    set_param(&st, P_ACTIVE, 1.0f);
    set_param(&st, P_FADER, 1.0f);
    process(&st, inputs, outputs, 576);
    for (int i = 0; i < 576; ++i)
        assert(std::fabs(output[i] - 0.5f * float(i + 1) / 576.0f) < 0.000002f);
    assert(get_param(&st, P_FADER) == 1.0f);

    set_param(&st, P_ACTIVE, 0.0f);
    process(&st, inputs, outputs, 576);
    for (int i = 0; i < 576; ++i)
        assert(std::fabs(output[i] - 0.5f * float(575 - i) / 576.0f) < 0.000002f);
    process(&st, inputs, outputs, 576);
    for (float v : output) assert(v == 0.0f);

    // Simultaneous mode and active changes honor the new target.
    set_param(&st, P_FADER, 0.0f);
    process(&st, inputs, outputs, 1);
    set_param(&st, P_ACTIVE, 0.0f);
    set_param(&st, P_FADER, 1.0f);
    process(&st, inputs, outputs, 1);
    assert(output[0] == 0.0f);
    set_param(&st, P_ACTIVE, 1.0f);
    process(&st, inputs, outputs, 1);
    assert(std::fabs(output[0] - 0.5f / 576.0f) < 0.000002f);
}
