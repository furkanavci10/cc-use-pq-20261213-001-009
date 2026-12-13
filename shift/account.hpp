#pragma once
#include "dispatch/valve.hpp"
#include <array>

namespace heat {
struct Account {
    double received = 0;
    double weakest = 0;
    int firstSupply = -1;
    int lastSupply = -1;
    int filledAt = -1;
    int served = 0;
    int unavailable = 0;
    int constrained = 0;
    int restricted = 0;
    int currentGap = 0;
    int longestGap = 0;
    int gapEnd = -1;
    int attempts() const;
    double due(const Ticket& order) const;
    std::string status(const Ticket& order, int cursor) const;
    void apply(const Ticket& order, const Grant& grant, const Decision& d);
    void check(const Ticket& order, int cursor) const;
};

struct Balance {
    double opening = 0;
    double offered = 0;
    double charged = 0;
    double lost = 0;
    double sent = 0;
    double highest = 0;
    double lowest = 0;
    double peakMinute = 0;
    int peakNode = 0;
    int blocked = 0;
    int curtailed = 0;
    int retries = 0;
    double residual(double remaining) const;
    void include(const Decision& d);
};

struct State {
    int cursor = 0;
    Field temperatures;
    Interlock lock;
    Balance totals;
    std::vector<Account> bills;
    Field received() const;
    static State open(const Plan& plan);
    void verify(const Plan& plan) const;
    void post(const Plan& plan, const Decision& d);
};
}
