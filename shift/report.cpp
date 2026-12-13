#include "shift/report.hpp"
#include <iomanip>
#include <set>
#include "brick/reserve.hpp"
#include <sstream>
#include <fstream>
#include <stdexcept>
#include <cmath>

namespace heat {
void report(std::ostream& out, const Plan& plan, const State& s) {
    const Brick brick(plan.slab);
    const auto r = brick.read(s.temperatures);
    const auto& b = s.totals;
    const auto energy = brick.stored(s.temperatures);
    out << std::setprecision(12);
    out << "shift id=" << plan.identity() << " minute=" << s.cursor
        << " horizon=" << plan.duration() << " cells=" << plan.slab.cells << '\n';
    out << "temperature min=" << r.low << " max=" << r.high << " mean=" << r.mean
        << " left=" << r.left << " right=" << r.right
        << " cold_node=" << r.cold << " hot_node=" << r.hot << '\n';
    out << "extrema peak=" << b.highest << " at=" << b.peakMinute
        << " node=" << b.peakNode << " trough=" << b.lowest << '\n';
    out << "protection trips=" << s.lock.trips << " held=" << s.lock.latched
        << " earliest=" << s.lock.releaseAt << " blocked=" << b.blocked
        << " reduced=" << b.curtailed << " rejected_trials=" << b.retries << '\n';
    out << "energy opening=" << b.opening << " offered=" << b.offered
        << " accepted=" << b.charged << " spilled=" << b.offered - b.charged
        << " loss=" << b.lost << " delivered=" << b.sent
        << " remaining=" << energy << " residual=" << b.residual(energy) << '\n';
    double overdue = 0;
    double pending = 0;
    int filled = 0;
    for (size_t i = 0; i < s.bills.size(); ++i) {
        const Account& a = s.bills[i];
        const Ticket& t = plan.orders[i];
        const auto status = a.status(t, s.cursor);
        if (status == "short") overdue += a.due(t);
        else if (status == "filled") ++filled;
        else pending += a.due(t);
        out << "ticket " << t.id << " port=" << portName(t.port)
            << " status=" << status << " received=" << a.received
            << " due=" << a.due(t) << " first=" << a.firstSupply
            << " last=" << a.lastSupply << " filled_at=" << a.filledAt;
        if (a.served) out << " min_grade=" << a.weakest;
        out << " serving=" << a.served << " cold=" << a.unavailable
            << " busy=" << a.constrained << " floor=" << a.restricted
            << " longest_gap=" << a.longestGap << " gap_end=" << a.gapEnd << '\n';
    }
    out << "settled count=" << filled << " overdue=" << overdue
        << " outstanding=" << pending << '\n';
}

void minuteLog(std::ostream& out, const Plan& plan, const Decision& d) {
    const auto r = Brick(plan.slab).read(d.field.end);
    out << std::setprecision(12);
    out << "step " << d.minute << " accepted=" << d.accepted
        << " trip=" << d.trip << " reset=" << d.reset << " held=" << d.next.latched
        << " valve=" << d.stage << " attempts=" << d.attempts
        << " left_kW=" << d.take.left << " right_kW=" << d.take.right
        << " left_min=" << d.field.leftMin << " right_min=" << d.field.rightMin
        << " peak=" << d.field.highest << " low=" << d.field.lowest
        << " mean_end=" << r.mean << " loss=" << d.field.loss
        << " substeps=" << d.field.substeps << '\n';
    for (size_t i = 0; i < d.grants.size(); ++i) {
        const auto& g = d.grants[i];
        if (!plan.orders[i].active(d.minute)) continue;
        out << "grant " << d.minute << ' ' << plan.orders[i].id
            << " kW=" << g.power << " reason=" << describe(g.reason) << '\n';
    }
}

void profile(std::ostream& out, const Plan& plan, const State& s) {
    out << std::setprecision(17) << "node,x,temperature,inventory_kWh\n";
    const int n = plan.slab.cells;
    for (int i = 0; i <= n; ++i) {
        double fraction = (i == 0 || i == n ? 0.5 : 1) / n;
        double energy = fraction * plan.slab.capacity * (s.temperatures[i] - plan.slab.floor);
        out << i << ',' << double(i) / n << ',' << s.temperatures[i] << ',' << energy << '\n';
    }
}

static std::set<double> openGrades(const Plan& plan, const State& state) {
    std::set<double> grades;
    for (size_t i = 0; i < plan.orders.size(); ++i) {
        const Ticket& ticket = plan.orders[i];
        if (state.cursor < ticket.until && state.bills[i].due(ticket) > tolerance)
            grades.insert(ticket.grade);
    }
    return grades;
}

void reserves(std::ostream& out, const Plan& p, const State& s) {
    out << std::setprecision(12);
    for (double grade : openGrades(p, s)) {
        const auto list = pockets(p.slab, s.temperatures, grade);
        double excess = 0;
        double width = 0;
        for (const auto& zone : list) {
            excess += zone.excess;
            width += zone.end - zone.begin;
            out << "zone grade=" << grade << " x0=" << zone.begin
                << " x1=" << zone.end << " excess=" << zone.excess
                << " peak=" << zone.peak << " x_peak=" << zone.position << '\n';
        }
        out << "reserve grade=" << grade << " zones=" << list.size()
            << " width=" << width << " excess=" << excess << '\n';
    }
}

void difference(std::ostream& out, const Plan& plan, const State& a, const State& b) {
    if (a.cursor > b.cursor) throw std::invalid_argument("reversed interval");
    const Comparison c = compare(plan, a, b);
    out << std::setprecision(12);
    out << "interval from=" << a.cursor << " until=" << b.cursor
        << " max_abs=" << c.maxDifference << " at_node=" << c.node
        << " rms=" << c.rms << " left_change=" << c.leftDelta
        << " right_change=" << c.rightDelta << '\n';
    const double input = b.totals.charged - a.totals.charged;
    const double load = b.totals.sent - a.totals.sent;
    const double loss = b.totals.lost - a.totals.lost;
    out << "net accepted=" << input << " delivered=" << load
        << " loss=" << loss << " inventory_change=" << c.storedDelta
        << " residual=" << input - load - loss - c.storedDelta << '\n';
    for (size_t i = 0; i < b.bills.size(); ++i) {
        const Account& old = a.bills[i];
        const Account& now = b.bills[i];
        const Ticket& t = plan.orders[i];
        out << "change " << t.id << " from=" << old.status(t, a.cursor)
            << " to=" << now.status(t, b.cursor)
            << " delivered=" << now.received - old.received
            << " active=" << now.attempts() - old.attempts()
            << " served=" << now.served - old.served << '\n';
    }
}

void gaps(std::ostream& out, const std::vector<Outage>& records) {
    for (const auto& gap : records)
        out << "gap " << gap.id << " from=" << gap.from << " until=" << gap.until
            << " cold=" << gap.temperature << " busy=" << gap.capacity
            << " floor=" << gap.floor << '\n';
}

void accuracy(std::ostream& out, const Witness& w) {
    out << std::setprecision(12);
    out << "reference minutes=" << w.minutes() << " linf=" << w.fieldError().absolute
        << " minute=" << w.fieldError().minute << " node=" << w.fieldError().node
        << " rms=" << w.peakRms() << " boundary=" << w.boundaryError().absolute
        << " port=" << w.portError().absolute << " loss=" << w.lossError() << '\n';
}

void memory(std::ostream& out) {
    std::ifstream status("/proc/self/status");
    std::string row;
    while (std::getline(status, row)) {
        if (row.rfind("VmHWM:", 0) != 0) continue;
        std::istringstream text(row.substr(6));
        long kib;
        std::string unit;
        if (text >> kib >> unit && unit == "kB" && kib > 0) {
            out << "peak_rss_kib=" << kib << '\n';
            return;
        }
    }
    throw std::runtime_error("Linux peak RSS unavailable");
}
}
