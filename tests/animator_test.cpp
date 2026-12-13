#include "../src/render/animator.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>

int main() {
    // 1. Exponential damping converges to target and settles cleanly
    float v60 = 0.0f;
    bool moving = true;
    int steps60 = 0;
    while (moving && steps60 < 500) {
        moving = anim::Damp(v60, 1.0f, 18.0f, 1.0f / 60.0f);
        ++steps60;
    }
    assert(!moving);
    assert(v60 == 1.0f);
    assert(steps60 < 60); // settles well within 1 second

    // 2. Frame-rate independence: 60Hz vs 120Hz after same elapsed time (0.1s)
    float a60 = 0.0f;
    for (int i = 0; i < 6; ++i) anim::Damp(a60, 100.0f, 12.0f, 1.0f / 60.0f, 0.0001f);
    float a120 = 0.0f;
    for (int i = 0; i < 12; ++i) anim::Damp(a120, 100.0f, 12.0f, 1.0f / 120.0f, 0.0001f);
    assert(std::fabs(a60 - a120) < 0.01f);

    // 3. Double damping settles cleanly
    double pct = 10.0;
    for (int i = 0; i < 120; ++i) anim::DampDouble(pct, 85.0, 10.5f, 1.0f / 60.0f, 0.05);
    assert(pct == 85.0);

    // 4. Color lerp clamping and midpoint
    D2D1_COLOR_F c0 = D2D1::ColorF(0.0f, 0.5f, 1.0f, 0.2f);
    D2D1_COLOR_F c1 = D2D1::ColorF(1.0f, 0.5f, 0.0f, 1.0f);
    D2D1_COLOR_F mid = anim::LerpColor(c0, c1, 0.5f);
    assert(std::fabs(mid.r - 0.5f) < 1e-5f);
    assert(std::fabs(mid.g - 0.5f) < 1e-5f);
    assert(std::fabs(mid.b - 0.5f) < 1e-5f);
    assert(std::fabs(mid.a - 0.6f) < 1e-5f);

    AlertMix cur = AlertMix::Load(70);
    assert(cur.warn == 1 && cur.hot == 0);
    assert(AlertMix::Load(69).warn == 0 && AlertMix::Load(87).warn == 1);
    assert(AlertMix::Load(77, true).warn == 0 && AlertMix::Load(78, true).warn == 1);
    assert(AlertMix::Load(89, true).warn == 1 && AlertMix::Load(90, true).hot == 1);
    assert(AlertMix::Temperature(65).warn == 0 && AlertMix::Temperature(66).warn == 1);
    assert(AlertMix::Temperature(79).warn == 1 && AlertMix::Temperature(80).hot == 1);
    const auto hot = AlertMix::Load(88);
    assert(cur.Step(hot, 1.f / 60) && cur.warn > 0 && cur.hot > 0);
    assert(std::fabs(cur.warn + cur.hot - 1) < 1e-5f);
    for (int i = 0; i < 60; ++i) cur.Step(hot, 1.f / 60);
    assert(!cur.Step(hot, 1.f / 60) && cur.warn == 0 && cur.hot == 1);

    // 5. Skip invisible changes, but keep the original fill and timing across segment boundaries.
    double load = 2.0;
    assert(!anim::DampMeter(load, 9.5, 1.f / 60, 10) && load == 9.5);
    assert(anim::MeterFill(load, 10) == 1.0f);
    assert(anim::DampMeter(load, 17, 1.f / 60, 10) && load > 9.5 && load < 17);
    assert(!anim::DampMeter(load, 42, 1.f / 60, 0) && load == 42);
    assert(anim::MeterFill(0, 5) == 0.0f && anim::MeterFill(0.2, 5) == 1.0f);
    assert(anim::MeterFill(100, 24) == 24.0f);
    for (int segments : {5, 7, 9, 10, 24}) {
        for (int sample = 0; sample <= 1000; ++sample) {
            double percent = sample / 10.0;
            float raw = static_cast<float>(percent / 100.0 * segments);
            for (int i = 0; i < segments; ++i) {
                float expected = i == 0 && percent > 0.1 ? 1.0f : std::clamp(raw - i, 0.0f, 1.0f);
                assert(std::clamp(anim::MeterFill(percent, segments) - i, 0.0f, 1.0f) == expected);
            }
        }
    }
    // 6. An old spike must stop flattening the visible curve as soon as it scrolls out.
    HistoryBuffer h;
    assert(ChartScale::From(h, false).network == 10240);
    h.count = ChartScale::kNetworkSamples;
    h.netDown[0] = 1000000;
    h.netUp[1] = 25000;
    assert(ChartScale::From(h, false).network == 1000000);
    ++h.count;
    assert(ChartScale::From(h, false).network == 25000);

    h = {};
    h.count = h.kCapacity;
    h.head = 5;
    h.netUp[4] = 18000;       // newest
    h.netDown[5] = 2000000;   // oldest
    h.cpu[4] = 60;
    h.gpu[5] = 97;
    h.igpu[0] = 95;
    auto scales = ChartScale::From(h, false);
    assert(scales.network == 18000 && scales.cpu == 81 && scales.gpu == 18);
    assert(ChartScale::From(h, true).gpu == 100);
    std::puts("PASS: animator damping, colors, meters and visible chart ranges");
    return 0;
}
