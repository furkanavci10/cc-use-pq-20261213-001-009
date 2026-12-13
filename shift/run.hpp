#pragma once
#include "shift/account.hpp"
#include <functional>

namespace heat {
using Observer = std::function<void(const Decision&, const State&)>;
class Shift {
public:
    explicit Shift(Plan plan);
    Shift(Plan plan, State resumed);
    Shift(const Shift&) = delete;
    Shift& operator=(const Shift&) = delete;
    const Plan& plan() const { return plan_; }
    const State& state() const { return state_; }
    Decision preview() const;
    void advance(int until, const Observer& observer = {});
private:
    Plan plan_;
    State state_;
    Dispatcher dispatcher_;
    bool running_ = false;
};
struct Comparison {
    double maxDifference;
    double rms;
    double leftDelta;
    double rightDelta;
    double storedDelta;
    int node;
};
Comparison compare(const Plan& plan, const State& a, const State& b);
}
