#include "brick/field.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <limits>

namespace heat {
namespace {
void within(double value, double lo, double hi, const char* what) {
    if (!std::isfinite(value) || value < lo || value > hi)
        throw std::invalid_argument(what);
}

void stage(const Field& old, const Field& rate, double dt, Field& out) {
    for (size_t j = 0; j < old.size(); ++j)
        out[j] = old[j] + dt * rate[j];
}
}

double Reading::at(Port p) const {
    return p == Port::left ? left : right;
}

double Trace::guaranteed(Port p) const {
    return p == Port::left ? leftMin : rightMin;
}

Brick::Brick(Slab s) : slab_(s) {
    if (s.cells < 8 || s.cells > 512)
        throw std::invalid_argument("cells outside 8..512");
    within(s.capacity, 0.1, 10000, "invalid capacity");
    within(s.diffusion, 0, 0.5, "invalid diffusivity");
    within(s.leakage, 0, 5, "invalid leakage");
    within(s.floor, -50, 450, "invalid lower limit");
    within(s.ceiling, s.floor + 1, 600, "invalid cutout");
    within(s.reset, s.floor, s.ceiling - 0.01, "invalid reset point");
    within(s.pump, 0, 100000, "invalid pump capacity");
    if (s.hold < 1 || s.hold > 1440)
        throw std::invalid_argument("invalid trip hold");
    dxRate_ = s.diffusion * s.cells * s.cells;
    const double pi = std::acos(-1.0);
    for (int i = 0; i <= s.cells; ++i)
        cosine_.push_back(std::cos(pi * i / s.cells));
}

Field Brick::start(double base, double slope, double bow) const {
    Field result;
    for (double c : cosine_)
        result.push_back(base + slope * c + bow * (2 * c * c - 1));
    const Reading initial = read(result);
    if (initial.low < slab_.floor || initial.high > slab_.ceiling)
        throw std::invalid_argument("initial profile outside protection limits");
    return result;
}

void Brick::check(const Field& field) const {
    if (field.size() != cosine_.size())
        throw std::invalid_argument("temperature grid does not match slab");
    for (double t : field)
        if (!std::isfinite(t))
            throw std::domain_error("nonfinite temperature");
}

Reading Brick::read(const Field& t) const {
    check(t);
    Reading r{t.front(), t.front(), 0, 0, 0, 0, 0};
    for (int i = 0; i <= slab_.cells; ++i) {
        double w = (i == 0 || i == slab_.cells) ? 0.5 : 1;
        double packet = t[i] * w / slab_.cells;
        r.mean += packet;
        r.left += packet * (1 + cosine_[i]);
        r.right += packet * (1 - cosine_[i]);
        if (t[i] < r.low) {
            r.low = t[i];
            r.cold = i;
        }
        if (t[i] > r.high) {
            r.high = t[i];
            r.hot = i;
        }
    }
    return r;
}

double Brick::stored(const Field& t) const {
    return (read(t).mean - slab_.floor) * slab_.capacity;
}

double Brick::stableStep() const {
    // The largest eigenvalue magnitude is bounded by 16*r/3 + leakage.
    const double radius = 16.0 * dxRate_ / 3 + slab_.leakage;
    return radius == 0 ? 1.0 : std::min(1.0, 2.0 / radius);
}

double Brick::derivative(const Field& t, const Field& input,
                         double room, Field& rate) const {
    const int n = slab_.cells;
    auto mirror = [n, &t](int i) {
        if (i < 0) return t[-i];
        if (i > n) return t[2 * n - i];
        return t[i];
    };
    double leakage = 0;
    for (int i = 0; i <= n; ++i) {
        const double lap = (16 * (mirror(i-1) + mirror(i+1))
                          - mirror(i-2) - mirror(i+2) - 30 * t[i]) / 12;
        const double sink = slab_.leakage * (t[i] - room);
        rate[i] = dxRate_ * lap + input[i] - sink;
        leakage += (i == 0 || i == n) ? 0.5 * sink : sink;
    }
    return slab_.capacity * leakage / n;
}

Trace Brick::evolve(const Field& from, Weather air, Load draw, double hours) const {
    Reading before = read(from);
    within(hours, 1e-10, 24.0, "invalid interval");
    within(air.room, -100, 800, "invalid ambient temperature");
    within(air.power, 0, 100000, "invalid heater power");
    within(air.bias, -1, 1, "invalid heater skew");
    within(draw.left, 0, 100000, "invalid left draw");
    within(draw.right, 0, 100000, "invalid right draw");
    const double cap = slab_.capacity;
    const int steps = static_cast<int>(std::ceil(hours / stableStep()));
    const double dt = hours / steps;
    Trace result{from, before.low, before.high, before.left, before.right,
                 0, 0, steps, before.hot, 0};
    const size_t m = from.size();
    Field input(m), a(m), b(m), c(m), d(m), work(m);
    for (size_t i = 0; i < m; ++i) {
        double u = cosine_[i];
        const double source = air.power * (1 + air.bias * u);
        const double sink = draw.left * (1 + u) + draw.right * (1 - u);
        input[i] = (source - sink) / cap;
    }
    Field& t = result.end;
    for (int k = 1; k <= steps; ++k) {
        const double l1 = derivative(t, input, air.room, a);
        stage(t, a, dt/2, work);
        const double l2 = derivative(work, input, air.room, b);
        stage(t, b, dt/2, work);
        const double l3 = derivative(work, input, air.room, c);
        stage(t, c, dt, work);
        const double l4 = derivative(work, input, air.room, d);
        for (size_t i = 0; i < m; ++i)
            t[i] += dt * (a[i] + 2*b[i] + 2*c[i] + d[i]) / 6;
        result.loss += dt * (l1 + 2*l2 + 2*l3 + l4) / 6;
        const Reading sample = read(t);
        result.lowest = std::min(result.lowest, sample.low);
        result.leftMin = std::min(result.leftMin, sample.left);
        result.rightMin = std::min(result.rightMin, sample.right);
        if (sample.high > result.highest) {
            result.highest = sample.high;
            result.hotNode = sample.hot;
            result.timeOfPeak = dt * k;
        }
    }
    const double supplied = (air.power - draw.total()) * hours;
    result.residual = (read(t).mean - before.mean) * cap - supplied + result.loss;
    if (!std::isfinite(result.residual) ||
        std::abs(result.residual) > 1e-8 * (1 + cap + std::abs(supplied)))
        throw std::runtime_error("field energy does not balance");
    return result;
}
}
