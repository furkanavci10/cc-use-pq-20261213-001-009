#include "tests/check.hpp"
#include <fstream>

namespace {
void resume(const Plan& p) {
    Shift whole(p);
    whole.advance(60);
    const auto expected = encode(p, whole.state());
    for (int split : {0, 5, 6, 10, 12, 18, 25, 29, 42, 59, 60}) {
        Shift first(p);
        first.advance(split);
        std::string file = encode(p, first.state());
        State middle = decode(p, file);
        CHECK(encode(p, middle) == file);
        Shift next(p, middle);
        next.advance(60);
        CHECK(encode(p, next.state()) == expected);
        near(compare(p, next.state(), whole.state()).rms, 0);
        CHECK(next.state().bills[1].longestGap == 17);
        CHECK(next.state().bills[1].gapEnd == 29);
    }
}

void rejectDamage(const Plan& p) {
    Shift shift(p);
    shift.advance(7);
    auto s = shift.state();
    const auto data = encode(p, s);
    fails([&]{ decode(p, data.substr(0, 50)); }, "footer");
    fails([&]{ decode(p, data + "x"); }, "damaged");
    auto changed = data;
    changed[5] = 'x';
    fails([&]{ decode(p, changed); }, "damaged");
    Plan q = p;
    q.orders.back().grade += 1;
    fails([&]{ decode(q, data); }, "expected");
    s.temperatures[0] = 101;
    fails([&]{ encode(p, s); }, "temperature outside");
    s = shift.state();
    s.temperatures[32] += 0.1;
    fails([&]{ encode(p, s); }, "inventory");
    s = shift.state();
    s.bills.front().received -= 0.1;
    fails([&]{ encode(p, s); }, "reconciliation");
    s = shift.state();
    s.lock.releaseAt = 9999;
    fails([&]{ encode(p, s); }, "timestamp");
    s = shift.state();
    ++s.bills.front().constrained;
    fails([&]{ encode(p, s); }, "active minute");
}

void atomicPost(const Plan& p) {
    Shift shift(p);
    const auto d = shift.preview();
    State a = shift.state();
    const auto original = encode(p, a);
    auto bad = d;
    bad.take.right += 2;
    fails([&]{ a.post(p, bad); }, "port");
    CHECK(encode(p, a) == original);
    bad = d;
    bad.field.end[0] += 0.1;
    fails([&]{ a.post(p, bad); }, "extremum");
    CHECK(encode(p, a) == original);
    bad = d;
    bad.field.end[32] += 0.1;
    fails([&]{ a.post(p, bad); }, "inventory");
    CHECK(encode(p, a) == original);
    a.post(p, d);
    const auto after = encode(p, a);
    fails([&]{ a.post(p, d); }, "stale");
    CHECK(encode(p, a) == after);
    shift.advance(1);
    CHECK(encode(p, shift.state()) == after);
}

void observer(const Plan& p) {
    Shift shift(p);
    fails([&]{
        shift.advance(5, [&](const Decision&, const State& s) {
            if (s.cursor == 3) shift.advance(4);
        });
    }, "nested");
    CHECK(shift.state().cursor == 3);
    fails([&]{ shift.advance(2); }, "invalid stopping");
    shift.advance(4);
    CHECK(shift.state().cursor == 4);
    Witness bad(p);
    fails([&]{ bad.observe(shift.preview(), shift.state()); }, "uninterrupted");
}

void interval(const Plan& p) {
    Shift shift(p);
    State a = shift.state();
    Interruptions log(p);
    std::vector<Outage> records;
    shift.advance(60, [&](const Decision& d, const State&) {
        for (const auto& r : log.observe(d)) records.push_back(r);
    });
    for (const auto& r : log.close()) records.push_back(r);
    CHECK(records.size() == 3);
    CHECK(records[0].id == "wash");
    CHECK(records[0].capacity == 4);
    CHECK(records[1].id == "dryer");
    CHECK(records[1].from == 12 && records[1].until == 29);
    CHECK(records[1].temperature == 17);
    CHECK(records[2].id == "trim");
    CHECK(records[2].temperature == 25);
    CHECK(log.close().empty());
    auto b = shift.state();
    auto c = compare(p, a, b);
    CHECK(c.maxDifference > 15);
    near(c.storedDelta, 140 - 162.5 - b.totals.lost);
    std::ostringstream out;
    difference(out, p, a, b);
    CHECK(out.str().find("change dryer from=pending to=short") != std::string::npos);
    fails([&]{ difference(out, p, b, a); }, "reversed");
    std::ostringstream summary;
    report(summary, p, b);
    CHECK(summary.str().find("overdue=33.5") != std::string::npos);
}

void disk(const Plan& p) {
    namespace fs = std::filesystem;
    Shift shift(p);
    shift.advance(6);
    save(p, shift.state(), "handover.state");
    const auto disk = load(p, "handover.state");
    CHECK(disk.lock.latched);
    State damaged = disk;
    damaged.cursor = 999;
    fails([&]{ save(p, damaged, "handover.state"); }, "minute");
    CHECK(encode(p, load(p, "handover.state")) == encode(p, disk));
    shift.advance(25);
    save(p, shift.state(), "handover.state");
    CHECK(load(p, "handover.state").cursor == 25);
    fs::remove("handover.state");
    fails([&]{ load(p, "handover.state"); }, "cannot open");
}
}

int main(int, char** argv) {
    auto p = readPlan(std::string(argv[1]) + "/sun.plan");
    resume(p);
    rejectDamage(p);
    atomicPost(p);
    observer(p);
    interval(p);
    disk(p);
}
