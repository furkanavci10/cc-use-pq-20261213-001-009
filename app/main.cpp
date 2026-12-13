#include "shift/report.hpp"
#include "shift/archive.hpp"
#include <charconv>
#include <iostream>
#include <set>
#include <stdexcept>

namespace {
using namespace heat;
namespace fs = std::filesystem;
struct Options {
    std::string action;
    std::string plan;
    std::string from;
    std::string write;
    std::string other;
    int end = -1;
    bool trace = false;
    bool rss = false;
    bool reference = false;
    bool outages = false;
};

int minute(const std::string& text) {
    int value = -1;
    const char* last = text.data() + text.size();
    auto parsed = std::from_chars(text.data(), last, value);
    if (parsed.ec != std::errc{} || parsed.ptr != last || value < 0)
        throw std::invalid_argument("expected a nonnegative stopping minute");
    return value;
}

void help(std::ostream& out) {
    out << "brickshift run PLAN [--from STATE] [--until MINUTE] [--save STATE]\n"
        << "                    [--trace] [--gaps] [--reference] [--rss]\n"
        << "brickshift show PLAN STATE\n"
        << "brickshift reserve PLAN STATE\n"
        << "brickshift profile PLAN STATE\n"
        << "brickshift compare PLAN EARLIER LATER\n";
}

Options arguments(int argc, char** argv) {
    if (argc < 3) throw std::invalid_argument("action and plan required");
    Options o;
    o.action = argv[1];
    o.plan = argv[2];
    if (o.action == "show" || o.action == "profile" || o.action == "reserve") {
        if (argc != 4) throw std::invalid_argument("one state required");
        o.from = argv[3];
    } else if (o.action == "compare") {
        if (argc != 5) throw std::invalid_argument("two states required");
        o.from = argv[3];
        o.other = argv[4];
    } else if (o.action == "run") {
        std::set<std::string> seen;
        for (int i = 3; i < argc; ++i) {
            std::string flag = argv[i];
            if (!seen.insert(flag).second)
                throw std::invalid_argument("repeated option " + flag);
            auto value = [&]() -> std::string {
                if (++i >= argc || !argv[i][0] || std::string(argv[i]).rfind("--", 0) == 0)
                    throw std::invalid_argument("missing value for " + flag);
                return argv[i];
            };
            if (flag == "--until") o.end = minute(value());
            else if (flag == "--from") o.from = value();
            else if (flag == "--save") o.write = value();
            else if (flag == "--trace") o.trace = true;
            else if (flag == "--gaps") o.outages = true;
            else if (flag == "--rss") o.rss = true;
            else if (flag == "--reference") o.reference = true;
            else throw std::invalid_argument("unknown flag " + flag);
        }
        if (o.reference && !o.from.empty())
            throw std::invalid_argument("reference requires a run from minute zero");
        if (!o.write.empty() && fs::exists(o.write) && fs::equivalent(o.plan, o.write))
            throw std::invalid_argument("checkpoint would overwrite the plan");
    } else {
        throw std::invalid_argument("unknown action " + o.action);
    }
    return o;
}

void execute(const Options& o, std::ostream& out) {
    Plan p = readPlan(o.plan);
    State initial = o.from.empty() ? State::open(p) : load(p, o.from);
    if (o.action == "show") {
        report(out, p, initial);
        return;
    }
    if (o.action == "reserve") {
        reserves(out, p, initial);
        return;
    }
    if (o.action == "profile") {
        profile(out, p, initial);
        return;
    }
    if (o.action == "compare") {
        difference(out, p, initial, load(p, o.other));
        return;
    }
    Shift shift(p, std::move(initial));
    Witness witness(p);
    Interruptions log(p);
    const int until = o.end < 0 ? p.duration() : o.end;
    shift.advance(until, [&](const Decision& d, const State& s) {
        if (o.trace) minuteLog(out, p, d);
        if (o.outages) gaps(out, log.observe(d));
        if (o.reference) witness.observe(d, s);
    });
    if (o.outages) gaps(out, log.close());
    report(out, p, shift.state());
    if (o.reference) accuracy(out, witness);
    if (o.rss) memory(out);
    out.flush();
    if (!out) throw std::runtime_error("report write error");
    if (!o.write.empty()) save(p, shift.state(), o.write);
}
}

int main(int argc, char** argv) {
    if (argc == 2 && std::string(argv[1]) == "--help") {
        help(std::cout);
        return 0;
    }
    try {
        execute(arguments(argc, argv), std::cout);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "brickshift: " << e.what() << '\n';
        return 2;
    }
}
