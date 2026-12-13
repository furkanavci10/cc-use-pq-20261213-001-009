#include "tests/check.hpp"

namespace {
void projection() {
    Slab s;
    Brick b(s);
    Field f = b.start(70, 12, 4);
    Reading r = b.read(f);
    near(r.mean, 70);
    near(r.left, 76);
    near(r.right, 64);
    near(r.high, 86);
    near(f.back(), 62);
    CHECK(r.hot == 0);
    CHECK(r.cold > s.cells / 2);
    near(b.stored(f), 600);
    auto reversed = f;
    std::reverse(reversed.begin(), reversed.end());
    Reading reflected = b.read(reversed);
    near(reflected.right, r.left);
    near(reflected.left, r.right);
    CHECK(reflected.cold == s.cells - r.cold);
    near(b.stored(reversed), b.stored(f));
}

void closedBox() {
    Slab s;
    s.leakage = 0;
    Brick brick(s);
    auto f = brick.start(70, 0, 0);
    Trace stand = brick.evolve(f, {25, 0, 0}, {}, 0.5);
    CHECK(stand.end == f);
    near(stand.loss, 0);
    Trace heat = brick.evolve(f, {30, 200, 0}, {50, 50}, 0.5);
    near(heat.highest, 75);
    near(heat.lowest, 70);
    near(heat.residual, 0);
    near(brick.stored(heat.end) - brick.stored(f), 50);
    auto same = brick.evolve(f, {20, 200, 1}, {200, 0}, 0.25);
    for (double t : same.end) near(t, 70);
    near(same.leftMin, 70);
    near(same.rightMin, 70);
}

void warmRoom() {
    Slab s;
    s.leakage = 0.25;
    Brick b(s);
    Trace t = b.evolve(b.start(50, 0, 0), {90, 0, 0}, {}, 1);
    double expected = 90 - 40 * std::exp(-0.25);
    near(b.read(t.end).mean, expected, 1e-8);
    CHECK(t.loss < 0);
    near(t.loss, s.capacity * (50 - expected), 1e-7);
    near(t.timeOfPeak, 1);
    near(t.highest, expected, 1e-8);
}

double spatial(int n) {
    Slab s;
    s.cells = n;
    s.diffusion = 0.04;
    s.leakage = 0;
    Brick b(s);
    const double pi = std::acos(-1.0);
    const double time = 0.35;
    const double decay = std::exp(-s.diffusion * 9 * pi * pi * time);
    Field initial;
    for (int i = 0; i <= n; ++i)
        initial.push_back(68 + 7 * std::cos(3 * pi * i / n));
    auto t = b.evolve(initial, {20, 0, 0}, {}, time);
    double err = 0;
    for (int i = 0; i <= n; ++i) {
        double exact = 68 + 7 * decay * std::cos(3 * pi * i / n);
        err = std::max(err, std::abs(t.end[i] - exact));
    }
    near(t.end.front(), 68 + 7 * decay, err + 1e-12);
    near(t.end.back(), 68 - 7 * decay, err + 1e-12);
    near(b.stored(t.end), b.stored(initial), 1e-9);
    std::cout << "cells=" << n << " linf=" << err
              << " left_error=" << std::abs(t.end.front() - 68 - 7*decay)
              << " right_error=" << std::abs(t.end.back() - 68 + 7*decay) << '\n';
    return err;
}

void convergence() {
    double a = spatial(16);
    double b = spatial(32);
    double c = spatial(64);
    double order1 = std::log2(a / b);
    double order2 = std::log2(b / c);
    std::cout << "observed_orders=" << order1 << ',' << order2 << '\n';
    CHECK(order1 > 3.8 && order1 < 4.2);
    CHECK(order2 > 3.9 && order2 < 4.1);
    CHECK(c < 2e-5);
}

void inventory() {
    Slab s;
    s.cells = 8;
    s.capacity = 8;
    Field t{12, 14, 10, 12, 10, 8, 10, 10, 14};
    auto zones = pockets(s, t, 10);
    CHECK(zones.size() == 3);
    near(zones[0].begin, 0);
    near(zones[0].end, 0.25);
    near(zones[0].excess, 5);
    near(zones[1].excess, 2);
    near(zones[2].position, 1);
    auto high = pockets(s, t, 13);
    CHECK(high.size() == 2);
    near(high[0].begin, 0.0625);
    near(high[0].end, 1.25/8);
    near(high[0].excess, 0.375);
    near(high[1].excess, 0.125);
    CHECK(pockets(s, t, 14).empty());
    auto all = pockets(s, t, 7);
    CHECK(all.size() == 1);
    near(all[0].excess, Brick(s).stored(t) + 3*s.capacity);
}

void badGrid() {
    Slab s;
    s.cells = 7;
    fails([&]{ Brick b(s); }, "cells");
    s.cells = 513;
    fails([&]{ Brick b(s); }, "cells");
    s.cells = 8;
    s.diffusion = -1;
    fails([&]{ Brick b(s); }, "diffusivity");
    s.diffusion = 0;
    Brick b(s);
    fails([&]{ b.start(0, 0, 0); }, "initial");
    fails([&]{ b.read(Field(8, 60)); }, "grid");
    auto f = b.start(50, 0, 0);
    fails([&]{ b.evolve(f, {}, {}, 0); }, "interval");
    fails([&]{ b.evolve(f, {20, 10, 2}, {}, 1); }, "skew");
    fails([&]{ b.evolve(f, {}, {-1, 0}, 1); }, "left");
    f[4] = std::nan("");
    fails([&]{ b.read(f); }, "nonfinite");
}

void forcedReference(const std::string& root) {
    Plan p = readPlan(root + "/sun.plan");
    Shift shift(p);
    Witness ref(p);
    near(ref.expected(0), 91);
    near(ref.expected(1), 79);
    fails([&]{ ref.expected(-0.01); }, "coordinate");
    shift.advance(p.duration(), [&](const Decision& d, const State& s) {
        ref.observe(d, s);
        near(d.field.residual, 0, 1e-9);
    });
    CHECK(ref.minutes() == 60);
    CHECK(ref.peakRms() < 1e-6);
    CHECK(ref.fieldError().absolute < 1e-6);
    CHECK(ref.boundaryError().absolute < 1e-6);
    CHECK(ref.portError().absolute < 1e-7);
    CHECK(ref.lossError() < 1e-8);
    accuracy(std::cout, ref);
}
}

int main(int, char** argv) {
    projection();
    closedBox();
    warmRoom();
    convergence();
    inventory();
    badGrid();
    forcedReference(argv[1]);
}
