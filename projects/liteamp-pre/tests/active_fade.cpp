#include <cassert>
#include <cmath>
#include "../src/active_fade.h"

int main()
{
    ActiveFade a{}, b{};
    a.init(48000.0f, 1.0f);
    b.init(48000.0f, 0.0f);
    a.target(0.0f);
    b.target(1.0f);
    for (int i = 1; i <= 576; ++i) {
        float x = a.next(), y = b.next();
        assert(std::fabs(x + y - 1.0f) < 0.000002f);
        assert(std::fabs(y - float(i) / 576.0f) < 0.000002f);
        if (i < 576) assert(x > 0.0f);
    }
    assert(a.silent() && b.next() == 1.0f);
    b.target(0.0f);
    for (int i = 0; i < 100; ++i) b.next();
    float current = b.gain;
    b.target(1.0f);
    float next = b.next();
    assert(next > current && next - current < 0.002f);
    for (int i = 1; i < 576; ++i) b.next();
    assert(b.gain == 1.0f);
}
