#include "shift/run.hpp"
#include <cmath>
#include <stdexcept>
#include <utility>

namespace heat {
Shift::Shift(Plan plan)
    : plan_(std::move(plan)), state_(State::open(plan_)), dispatcher_(plan_) {}

Shift::Shift(Plan plan, State resumed)
    : plan_(std::move(plan)), state_(std::move(resumed)), dispatcher_(plan_) {
    plan_.validate();
    state_.verify(plan_);
}

Decision Shift::preview() const {
    if (state_.cursor >= plan_.duration())
        throw std::out_of_range("shift has ended");
    return dispatcher_.select(state_.cursor, state_.temperatures,
                              state_.lock, state_.received());
}

void Shift::advance(int until, const Observer& observer) {
    if (running_) throw std::logic_error("nested advance");
    if (until < state_.cursor || until > plan_.duration())
        throw std::out_of_range("invalid stopping minute");
    running_ = true;
    try {
        while (state_.cursor < until) {
            Decision minute = preview();
            state_.post(plan_, minute);
            if (observer) observer(minute, state_);
        }
    } catch (...) {
        running_ = false;
        throw;
    }
    running_ = false;
}

Comparison compare(const Plan& plan, const State& a, const State& b) {
    a.verify(plan);
    b.verify(plan);
    Brick brick(plan.slab);
    const auto first = brick.read(a.temperatures);
    const auto second = brick.read(b.temperatures);
    Comparison c{};
    c.leftDelta = second.left - first.left;
    c.rightDelta = second.right - first.right;
    c.storedDelta = brick.stored(b.temperatures) - brick.stored(a.temperatures);
    const int n = plan.slab.cells;
    for (int i = 0; i <= n; ++i) {
        double change = std::abs(a.temperatures[i] - b.temperatures[i]);
        double weight = i == 0 || i == n ? 0.5 : 1;
        c.rms += weight * change * change;
        if (change > c.maxDifference) {
            c.maxDifference = change;
            c.node = i;
        }
    }
    c.rms = std::sqrt(c.rms / n);
    return c;
}
}
