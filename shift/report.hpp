#pragma once
#include "shift/audit.hpp"
#include <ostream>

namespace heat {
void report(std::ostream& out, const Plan& plan, const State& s);
void minuteLog(std::ostream& out, const Plan& plan, const Decision& d);
void profile(std::ostream& out, const Plan& plan, const State& s);
void reserves(std::ostream& out, const Plan& plan, const State& s);
void difference(std::ostream& out, const Plan& plan, const State& a, const State& b);
void gaps(std::ostream& out, const std::vector<Outage>& records);
void accuracy(std::ostream& out, const Witness& w);
void memory(std::ostream& out);
}
