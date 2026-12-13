#include "dispatch/valve.hpp"
#include <algorithm>
#include <numeric>
#include <tuple>
#include <stdexcept>

namespace heat {
std::string describe(Reason reason) {
    switch (reason) {
        case Reason::future: return "waiting";
        case Reason::closed: return "expired";
        case Reason::complete: return "filled";
        case Reason::supply: return "supply";
        case Reason::cold: return "inlet-cold";
        case Reason::pump: return "capacity";
        case Reason::rebound: return "grade-drop";
        case Reason::floor: return "floor";
    }
    throw std::logic_error("unknown dispatch code");
}

Dispatcher::Dispatcher(const Plan& p) : plan_(p), brick_(p.slab) {
    priority_.resize(p.orders.size());
    std::iota(priority_.begin(), priority_.end(), 0);
    std::sort(priority_.begin(), priority_.end(), [&](size_t a, size_t b) {
        const auto& x = p.orders[a];
        const auto& y = p.orders[b];
        return std::tie(x.rank, x.until, x.id) < std::tie(y.rank, y.until, y.id);
    });
}

Load Dispatcher::allocate(std::vector<Grant>& result, const Field& delivered,
                          int minute, Reading initial, const std::vector<bool>& rejected,
                          int stage) const {
    double free = plan_.slab.pump * stage / 4;
    Load load;
    for (size_t i : priority_) {
        const Ticket& request = plan_.orders[i];
        double need = request.kWh - delivered[i];
        Grant& grant = result[i];
        grant.power = 0;
        if (need <= tolerance) {
            grant.reason = Reason::complete;
        } else if (minute < request.first) {
            grant.reason = Reason::future;
        } else if (!request.active(minute)) {
            grant.reason = Reason::closed;
        } else if (initial.at(request.port) + tolerance < request.grade) {
            grant.reason = Reason::cold;
        } else if (rejected[i]) {
            grant.reason = Reason::rebound;
        } else if (stage == 0) {
            grant.reason = Reason::floor;
        } else if (free <= tolerance) {
            grant.reason = Reason::pump;
        } else {
            grant.power = std::min({need / minuteHours, request.maxPower, free});
            grant.reason = Reason::supply;
            free -= grant.power;
            if (request.port == Port::left)
                load.left += grant.power;
            else
                load.right += grant.power;
        }
    }
    return load;
}

Decision Dispatcher::select(int minute, const Field& start, const Interlock& lock,
                            const Field& delivered) const {
    if (delivered.size() != plan_.orders.size())
        throw std::invalid_argument("missing ticket balances");
    Decision d{};
    d.minute = minute;
    d.requested = plan_.at(minute);
    d.next = lock;
    const Slab& s = plan_.slab;
    Reading initial = brick_.read(start);
    if (lock.latched && minute >= lock.releaseAt && initial.high <= s.reset + tolerance) {
        d.next.latched = false;
        d.next.releaseAt = 0;
        d.reset = true;
    }
    Weather weather = d.requested;
    if (!d.next.latched && weather.power > 0) {
        // Charging must remain safe even if all withdrawals disappear.
        Trace unloaded = brick_.evolve(start, weather, {}, minuteHours);
        if (unloaded.highest > s.ceiling + tolerance) {
            d.trip = true;
            d.next.latched = true;
            d.next.releaseAt = minute + s.hold;
            ++d.next.trips;
        }
    }
    if (d.next.latched) weather.power = 0;
    d.accepted = weather.power;
    d.grants.resize(plan_.orders.size());
    for (int stage = 4; stage >= 0; --stage) {
        std::vector<bool> rejected(plan_.orders.size(), false);
        while (true) {
            ++d.attempts;
            d.take = allocate(d.grants, delivered, minute, initial, rejected, stage);
            Trace trial = brick_.evolve(start, weather, d.take, minuteHours);
            if (trial.lowest < s.floor - tolerance) break;
            if (trial.highest > s.ceiling + tolerance)
                throw std::runtime_error("unsafe passive profile, shift stopped");
            bool retry = false;
            for (size_t i : priority_) {
                if (d.grants[i].power == 0) continue;
                const Ticket& t = plan_.orders[i];
                if (trial.guaranteed(t.port) + tolerance < t.grade) {
                    rejected[i] = true;
                    retry = true;
                }
            }
            if (retry) continue;
            d.field = std::move(trial);
            d.stage = stage;
            return d;
        }
    }
    throw std::runtime_error("no safe valve position");
}
}
