// Host: g++ -std=c++14 tests/current_control_test.cpp -o .pio/current_test.exe
#include "../src/current_control.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <cstring>

int main() {
    foc::PhaseCheck good{}, swapped{}, inverted{}, missing{};
    for (int i = 0; i < 350; ++i) {
        float theta = i * 6.2831853f / 350;
        float a = 0.28f * cosf(theta) + 0.035f * sinf(11 * theta);
        float b = 0.28f * cosf(theta - 2.0943951f);
        good.add(theta, a, b);
        swapped.add(theta, b, a);
        inverted.add(theta, -a, b);
        missing.add(theta, a, 0);
    }
    assert(good.valid() && !swapped.valid() && !inverted.valid() && !missing.valid());
    assert(good.match(0, 0) > 0.98f && good.match(1, 1) > 0.98f);
    assert(!std::strcmp(swapped.issue(0), "tracks other phase"));
    assert(!std::strcmp(inverted.issue(0), "opposite polarity"));
    assert(!std::strcmp(missing.issue(1), "weak/no response"));
    assert(!missing.issue(0) && missing.match(1, 1) == 0);
    assert(!foc::PhaseCheck{}.valid());

    // Synthetic rotating currents at positive and negative torque.
    for (int sign : {-1, 1}) {
        foc::CurrentLoop loop{};
        for (int i = 0; i < 500; ++i) {
            float theta = sign * 0.04f * i;
            float a = -sign * 0.20f * sinf(theta);
            float b = -sign * 0.20f * sinf(theta - 2.0943951f);
            loop.update(sign * 200, theta, a, b, 0.002f, 1);
            assert(fabsf(loop.target) <= 0.30f && hypotf(loop.vd, loop.vq) <= 1.00001f);
        }
        assert(fabsf(loop.id) < 0.001f && fabsf(loop.iq - sign * 0.2f) < 0.001f);
        assert(sign * loop.vq > 0.95f);
        for (int i = 0; i < 100; ++i)
            loop.update(-sign * 200, 0, 0, 0, 0.002f, 1);
        assert(sign * loop.vq < -0.95f);
    }
    // Simplified stationary RL winding, not a physical motor validation.
    foc::CurrentLoop loop{};
    float iq = 0;
    for (int i = 0; i < 250; ++i) {
        loop.update(100, 0, 0, 0.8660254f * iq, 0.002f, 1);
        iq += (loop.vq / 2.3f - iq) * (1 - expf(-0.002f * 2.3f / 0.00086f));
    }
    assert(fabsf(iq - 0.30f) < 0.005f);
    puts("PASS: mapping, dq feedback, saturation, reversal, stationary RL model");
}
