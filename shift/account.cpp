#include "shift/account.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <numeric>

namespace heat {
namespace {
void require(bool ok, const std::string& message) {
    if (!ok) throw std::runtime_error("ledger: " + message);
}
bool equal(double a, double b) {
    return std::abs(a - b) <= 1e-7 + 1e-10 * std::max(std::abs(a), std::abs(b));
}
}

int Account::attempts() const {
    return served + unavailable + constrained + restricted;
}

double Account::due(const Ticket& order) const {
    return std::max(0.0, order.kWh - received);
}

std::string Account::status(const Ticket& order, int cursor) const {
    if (due(order) <= tolerance) return "filled";
    if (cursor >= order.until) return "short";
    if (cursor < order.first) return "pending";
    return "open";
}

void Account::apply(const Ticket& order, const Grant& grant, const Decision& d) {
    if (!order.active(d.minute) || due(order) <= tolerance) {
        require(grant.power == 0, "payment outside window");
        return;
    }
    if (grant.reason == Reason::supply) {
        const double heat = grant.power * minuteHours;
        require(heat > 0 && heat <= due(order) + tolerance, "overdelivery");
        require(grant.power <= order.maxPower + tolerance, "rate exceeded");
        double quality = d.field.guaranteed(order.port);
        require(quality + tolerance >= order.grade, "below grade");
        if (served == 0) {
            firstSupply = d.minute;
            weakest = quality;
        } else {
            weakest = std::min(weakest, quality);
        }
        lastSupply = d.minute;
        ++served;
        currentGap = 0;
        received += heat;
        if (due(order) <= tolerance) filledAt = d.minute + 1;
        return;
    }
    require(grant.power == 0, "uncredited draw");
    switch (grant.reason) {
        case Reason::cold:
        case Reason::rebound:
            ++unavailable;
            break;
        case Reason::pump:
            ++constrained;
            break;
        case Reason::floor:
            ++restricted;
            break;
        default:
            throw std::runtime_error("missing decision on open ticket");
    }
    ++currentGap;
    if (currentGap > longestGap) {
        longestGap = currentGap;
        gapEnd = d.minute + 1;
    }
}

void Account::check(const Ticket& order, int cursor) const {
    int stop = std::min(cursor, order.until);
    int span = std::max(0, stop - order.first);
    for (int count : {served, unavailable, constrained, restricted, currentGap, longestGap})
        require(count >= 0 && count <= span, "invalid service counters");
    require(received >= 0 && received <= order.kWh + tolerance, "bad ticket balance");
    require(received <= served * order.maxPower * minuteHours + tolerance, "impossible rate");
    if (served == 0) {
        require(received == 0 && weakest == 0, "unearned heat");
        require(firstSupply == -1 && lastSupply == -1, "invalid empty interval");
    } else {
        require(received > 0 && weakest + tolerance >= order.grade, "invalid service");
        require(firstSupply >= order.first && lastSupply < stop &&
                lastSupply >= firstSupply && lastSupply - firstSupply + 1 >= served,
                "invalid service interval");
    }
    if (due(order) <= tolerance) {
        require(filledAt == lastSupply + 1 && filledAt <= stop, "invalid completion");
        stop = filledAt;
    } else {
        require(filledAt == -1, "premature completion");
    }
    require(attempts() == std::max(0, stop - order.first), "missing active minute");
    int tail = served ? stop - lastSupply - 1 : attempts();
    require(currentGap == tail && currentGap <= longestGap, "gap drift");
    require(longestGap <= attempts() - served, "impossible outage");
    if (longestGap)
        require(gapEnd >= order.first + longestGap && gapEnd <= stop, "bad outage end");
    else
        require(gapEnd == -1 && attempts() == served, "missing outage");
}

double Balance::residual(double remaining) const {
    return opening + charged - sent - lost - remaining;
}

void Balance::include(const Decision& d) {
    offered += d.requested.power * minuteHours;
    charged += d.accepted * minuteHours;
    sent += d.take.total() * minuteHours;
    lost += d.field.loss;
    if (d.next.latched) ++blocked;
    if (d.stage < 4) ++curtailed;
    retries += d.attempts - 1;
    if (d.field.highest > highest) {
        highest = d.field.highest;
        peakMinute = d.minute + d.field.timeOfPeak / minuteHours;
        peakNode = d.field.hotNode;
    }
    lowest = std::min(lowest, d.field.lowest);
}

Field State::received() const {
    Field r;
    r.reserve(bills.size());
    for (const auto& bill : bills) r.push_back(bill.received);
    return r;
}

State State::open(const Plan& plan) {
    plan.validate();
    State s;
    Brick brick(plan.slab);
    s.temperatures = brick.start(plan.base, plan.slope, plan.bow);
    s.bills.resize(plan.orders.size());
    const auto initial = brick.read(s.temperatures);
    s.totals.opening = brick.stored(s.temperatures);
    s.totals.highest = initial.high;
    s.totals.lowest = initial.low;
    s.totals.peakNode = initial.hot;
    return s;
}

void State::verify(const Plan& plan) const {
    require(cursor >= 0 && cursor <= plan.duration(), "bad minute");
    require(bills.size() == plan.orders.size(), "ticket list mismatch");
    Brick brick(plan.slab);
    const auto now = brick.read(temperatures);
    const Balance& b = totals;
    require(now.low >= plan.slab.floor - tolerance &&
            now.high <= plan.slab.ceiling + tolerance, "temperature outside limits");
    require(b.highest >= now.high && b.lowest <= now.low &&
            b.highest <= plan.slab.ceiling + tolerance &&
            b.lowest >= plan.slab.floor - tolerance, "invalid extremum");
    require(b.peakMinute >= 0 && b.peakMinute <= cursor + tolerance &&
            b.peakNode >= 0 && b.peakNode <= plan.slab.cells, "peak location");
    require(b.blocked >= 0 && b.blocked <= cursor && lock.trips >= 0 &&
            lock.trips <= b.blocked, "trip count");
    if (lock.latched)
        require(lock.trips > 0 && lock.releaseAt >= plan.slab.hold &&
                lock.releaseAt < cursor + plan.slab.hold, "trip timestamp");
    else
        require(lock.releaseAt == 0, "inactive lock has timer");
    require(b.curtailed >= 0 && b.curtailed <= cursor && b.retries >= 0,
            "invalid valve statistics");
    Field seed = brick.start(plan.base, plan.slope, plan.bow);
    require(equal(b.opening, brick.stored(seed)), "opening inventory mismatch");
    double offer = 0;
    for (const auto& p : plan.periods) {
        if (cursor <= p.first) break;
        offer += (std::min(cursor, p.until) - p.first) * minuteHours * p.air.power;
    }
    require(equal(b.offered, offer) && b.charged >= 0 &&
            b.charged <= b.offered + tolerance, "charge mismatch");
    double sum = 0;
    for (size_t i = 0; i < bills.size(); ++i) {
        bills[i].check(plan.orders[i], cursor);
        sum += bills[i].received;
    }
    require(equal(b.sent, sum), "ticket reconciliation failed");
    const double scale = 1 + b.opening + b.charged + std::abs(b.lost);
    require(std::abs(b.residual(brick.stored(temperatures))) <= 1e-7 + 1e-9 * scale,
            "unbalanced heat inventory");
}

void State::post(const Plan& plan, const Decision& d) {
    require(cursor == d.minute && cursor < plan.duration(), "stale dispatch");
    require(d.grants.size() == bills.size(), "missing grant");
    State candidate = *this;
    Load accounted;
    for (size_t i = 0; i < bills.size(); ++i) {
        const auto& order = plan.orders.at(i);
        candidate.bills[i].apply(order, d.grants[i], d);
        double& port = order.port == Port::left ? accounted.left : accounted.right;
        port += d.grants[i].power;
    }
    require(equal(accounted.left, d.take.left) &&
            equal(accounted.right, d.take.right), "wrong take by port");
    require(d.take.total() <= plan.slab.pump + tolerance, "pump overload");
    candidate.temperatures = d.field.end;
    candidate.lock = d.next;
    candidate.totals.include(d);
    ++candidate.cursor;
    candidate.verify(plan);
    *this = std::move(candidate);
}
}
