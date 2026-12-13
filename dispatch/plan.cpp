#include "dispatch/plan.hpp"
#include <sstream>
#include <fstream>
#include <algorithm>
#include <stdexcept>
#include <iomanip>
#include <cmath>
#include <set>

namespace heat {
std::string digest(const std::string& data) {
    std::uint64_t value = 14695981039346656037ULL;
    for (unsigned char c : data) {
        value ^= c;
        value *= 1099511628211ULL;
    }
    std::ostringstream s;
    s << std::hex << std::setw(16) << std::setfill('0') << value;
    return s.str();
}

std::string portName(Port p) {
    return p == Port::left ? "L" : "R";
}

bool Ticket::active(int minute) const {
    return minute >= first && minute < until;
}

int Plan::duration() const {
    return periods.empty() ? 0 : periods.back().until;
}

Weather Plan::at(int minute) const {
    auto it = std::upper_bound(periods.begin(), periods.end(), minute,
        [](int t, const Period& p) { return t < p.until; });
    if (it == periods.end() || minute < it->first)
        throw std::out_of_range("no weather for minute");
    return it->air;
}

size_t Plan::index(const std::string& id) const {
    for (size_t i = 0; i < orders.size(); ++i)
        if (orders[i].id == id) return i;
    throw std::invalid_argument("unknown ticket: " + id);
}

void Plan::validate() const {
    Brick brick(slab);
    brick.start(base, slope, bow);
    if (periods.empty() || duration() > 10080)
        throw std::invalid_argument("schedule requires 1..10080 minutes");
    int cursor = 0;
    for (const auto& p : periods) {
        if (p.first != cursor || p.until <= p.first)
            throw std::invalid_argument("period gap, overlap or reversal");
        const Weather& w = p.air;
        if (!(w.room >= slab.floor && w.room <= slab.ceiling))
            throw std::invalid_argument("ambient outside operating envelope");
        if (!(w.power >= 0 && w.power <= 100000 && std::abs(w.bias) <= 1))
            throw std::invalid_argument("invalid charging profile");
        cursor = p.until;
    }
    if (orders.size() > 256)
        throw std::invalid_argument("at most 256 tickets");
    std::set<std::string> seen;
    for (const auto& t : orders) {
        const std::string allowed =
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-";
        if (t.id.empty() || t.id.size() > 40 ||
            t.id.find_first_not_of(allowed) != std::string::npos)
            throw std::invalid_argument("bad ticket name");
        if (!seen.insert(t.id).second)
            throw std::invalid_argument("duplicate ticket: " + t.id);
        if (t.first < 0 || t.first >= t.until || t.until > cursor)
            throw std::invalid_argument("ticket window outside shift: " + t.id);
        if (t.rank < 0 || t.rank > 99)
            throw std::invalid_argument("priority outside 0..99");
        if (!(t.kWh >= 1e-6 && t.kWh <= 1e8 &&
              t.maxPower >= 1e-5 && t.maxPower <= 100000))
            throw std::invalid_argument("invalid order amount or flow");
        if (!(t.grade >= slab.floor && t.grade <= slab.ceiling))
            throw std::invalid_argument("invalid supply temperature");
    }
}

std::string Plan::canonical() const {
    std::ostringstream out;
    out << std::setprecision(17);
    out << "brick " << slab.cells << ' ' << slab.capacity << ' '
        << slab.diffusion << ' ' << slab.leakage << ' ' << slab.floor
        << ' ' << slab.ceiling << ' ' << slab.reset << ' ' << slab.hold
        << ' ' << slab.pump << '\n';
    out << "initial " << base << ' ' << slope << ' ' << bow << '\n';
    for (const auto& p : periods)
        out << "period " << p.first << ' ' << p.until << ' ' << p.air.room
            << ' ' << p.air.power << ' ' << p.air.bias << '\n';
    for (const auto& t : orders)
        out << "ticket " << t.id << ' ' << portName(t.port) << ' ' << t.first
            << ' ' << t.until << ' ' << t.rank << ' ' << t.kWh << ' '
            << t.maxPower << ' ' << t.grade << '\n';
    return out.str();
}

std::string Plan::identity() const {
    return digest(canonical());
}

Plan parse(std::istream& input) {
    Plan plan;
    bool slabSeen = false;
    bool initialSeen = false;
    std::string line;
    int n = 0;
    while (std::getline(input, line)) {
        ++n;
        std::istringstream row(line.substr(0, line.find('#')));
        std::string tag;
        if (!(row >> tag)) continue;
        auto fail = [&](const std::string& message) {
            throw std::invalid_argument("line " + std::to_string(n) + ": " + message);
        };
        std::istringstream tokens(line.substr(0, line.find('#')));
        int fields = 0;
        std::string word;
        while (tokens >> word) ++fields;
        if (tag == "brick") {
            if (slabSeen) fail("duplicate brick");
            slabSeen = true;
            auto& s = plan.slab;
            row >> s.cells >> s.capacity >> s.diffusion >> s.leakage
                >> s.floor >> s.ceiling >> s.reset >> s.hold >> s.pump;
        } else if (tag == "initial") {
            if (initialSeen) fail("duplicate initial");
            initialSeen = true;
            row >> plan.base >> plan.slope >> plan.bow;
        } else if (tag == "period") {
            Period p{};
            row >> p.first >> p.until >> p.air.room >> p.air.power >> p.air.bias;
            plan.periods.push_back(p);
        } else if (tag == "ticket") {
            Ticket t{};
            std::string side;
            row >> t.id >> side >> t.first >> t.until >> t.rank
                >> t.kWh >> t.maxPower >> t.grade;
            if (side != "L" && side != "R") fail("unknown port");
            t.port = side == "L" ? Port::left : Port::right;
            plan.orders.push_back(t);
        } else {
            fail("unknown record " + tag);
        }
        if (!row) fail("missing or invalid field in " + tag);
        std::string extra;
        if (row >> extra) fail("trailing data in " + tag);
        const int expected = tag == "brick" ? 10 : tag == "period" ? 6 :
                             tag == "ticket" ? 9 : 4;
        if (fields != expected) fail("invalid field separation");
        if (plan.periods.size() > 10080 || plan.orders.size() > 256)
            fail("schedule too large");
    }
    if (input.bad()) throw std::runtime_error("plan read error");
    if (!slabSeen || !initialSeen)
        throw std::invalid_argument("brick and initial are required");
    plan.validate();
    return plan;
}

Plan readPlan(const std::string& path) {
    std::ifstream input(path);
    if (!input) throw std::runtime_error("cannot open plan: " + path);
    return parse(input);
}
}
