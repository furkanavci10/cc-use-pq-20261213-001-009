#include "shift/audit.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace heat {
namespace {
long double mode(long double u, long double decay, long double input) {
    constexpr long double dt = 1.0L / 60;
    if (decay == 0) return u + dt * input;
    const long double multiplier = std::expm1(-decay * dt);
    return u + multiplier * (u - input / decay);
}

long double pi() {
    return std::acos(-1.0L);
}
}

void ErrorRecord::observe(double error, int at, int index) {
    if (!std::isfinite(error))
        throw std::runtime_error("nonfinite reference error");
    if (std::abs(error) > absolute) {
        absolute = std::abs(error);
        minute = at;
        node = index;
    }
}

Witness::Witness(const Plan& p)
    : slab_(p.slab), mean_(p.base), tilt_(p.slope), bow_(p.bow) {}

double Witness::expected(double x) const {
    if (!(x >= 0 && x <= 1))
        throw std::out_of_range("reference coordinate");
    return static_cast<double>(mean_ + tilt_ * std::cos(pi() * x)
                               + bow_ * std::cos(2 * pi() * x));
}

void Witness::observe(const Decision& d, const State& state) {
    if (minute_ != d.minute || state.cursor != minute_ + 1)
        throw std::invalid_argument("reference needs uninterrupted history");
    const long double loss = slab_.leakage;
    const long double eigen = slab_.diffusion * pi() * pi();
    const long double net = d.accepted - d.take.left - d.take.right;
    const long double skew = d.accepted * d.requested.bias - d.take.left + d.take.right;
    const long double before = mean_;
    mean_ = mode(mean_, loss, net / slab_.capacity + loss * d.requested.room);
    tilt_ = mode(tilt_, loss + eigen, skew / slab_.capacity);
    bow_ = mode(bow_, loss + 4 * eigen, 0);
    loss_ += net / 60 - (mean_ - before) * slab_.capacity;
    ++minute_;
    const double leakageDifference = static_cast<double>(loss_) - state.totals.lost;
    lossError_ = std::max(lossError_, std::abs(leakageDifference));
    const int n = slab_.cells;
    double weighted = 0;
    for (int i = 0; i <= n; ++i) {
        const double x = double(i) / n;
        const double error = state.temperatures.at(i) - expected(x);
        field_.observe(error, minute_, i);
        bool edge = i == 0 || i == n;
        if (edge) boundary_.observe(error, minute_, i);
        weighted += (edge ? 0.5 : 1) * error * error;
    }
    rms_ = std::max(rms_, std::sqrt(weighted / n));
    const auto sensors = Brick(slab_).read(state.temperatures);
    port_.observe(sensors.left - (mean_ + tilt_ / 2), minute_, 0);
    port_.observe(sensors.right - (mean_ - tilt_ / 2), minute_, n);
}

Interruptions::Interruptions(const Plan& plan) {
    for (const auto& t : plan.orders)
        open_.push_back({t.id, -1, -1, 0, 0, 0});
}

void Interruptions::flush(Outage& gap, std::vector<Outage>& result) {
    if (gap.from < 0) return;
    result.push_back(gap);
    gap = {gap.id, -1, -1, 0, 0, 0};
}

std::vector<Outage> Interruptions::observe(const Decision& d) {
    if (last_ >= 0 && d.minute != last_ + 1)
        throw std::logic_error("non-contiguous interruption history");
    if (d.grants.size() != open_.size())
        throw std::logic_error("wrong interruption list");
    last_ = d.minute;
    std::vector<Outage> closed;
    for (size_t i = 0; i < open_.size(); ++i) {
        auto& gap = open_[i];
        switch (d.grants[i].reason) {
            case Reason::cold:
            case Reason::rebound:
                ++gap.temperature;
                break;
            case Reason::pump:
                ++gap.capacity;
                break;
            case Reason::floor:
                ++gap.floor;
                break;
            default:
                flush(gap, closed);
                continue;
        }
        if (gap.from < 0) gap.from = d.minute;
        gap.until = d.minute + 1;
    }
    return closed;
}

std::vector<Outage> Interruptions::close() {
    std::vector<Outage> closed;
    for (auto& gap : open_) flush(gap, closed);
    return closed;
}
}
