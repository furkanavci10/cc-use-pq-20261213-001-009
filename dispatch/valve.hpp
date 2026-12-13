#pragma once
#include "dispatch/plan.hpp"

namespace heat {
constexpr double tolerance = 1e-9;
constexpr double minuteHours = 1.0 / 60;

enum class Reason { future, closed, complete, supply, cold, pump, rebound, floor };
std::string describe(Reason reason);

struct Grant {
    double power = 0;
    Reason reason = Reason::future;
};

struct Interlock {
    bool latched = false;
    int releaseAt = 0;
    int trips = 0;
};

struct Decision {
    int minute;
    Weather requested;
    double accepted;
    bool trip;
    bool reset;
    Interlock next;
    int stage;
    int attempts;
    std::vector<Grant> grants;
    Load take;
    Trace field;
};

class Dispatcher {
public:
    explicit Dispatcher(const Plan& plan);
    Decision select(int minute, const Field& start, const Interlock& lock,
                    const Field& delivered) const;
private:
    const Plan& plan_;
    Brick brick_;
    std::vector<size_t> priority_;
    Load allocate(std::vector<Grant>& result, const Field& delivered,
                  int minute, Reading initial, const std::vector<bool>& rejected,
                  int stage) const;
};
}
