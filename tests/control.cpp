#include "tests/check.hpp"

namespace {
void validation() {
    const Plan p = simple();
    const std::string text = p.canonical();
    CHECK(from(text).identity() == p.identity());
    CHECK(from("# run\n" + text).canonical() == text);
    CHECK(p.at(0).room == 20);
    fails([&]{ p.at(10); }, "no weather");
    fails([&]{ p.at(-1); }, "no weather");
    fails([&]{ from(""); }, "required");
    fails([&]{ from(text + text); }, "duplicate");
    fails([&]{ from(text + "initial 3 4 5"); }, "duplicate");
    fails([&]{ from(text + "unknown"); }, "unknown");
    fails([&]{ from(text + "period 11 12 20 0 0"); }, "gap");
    fails([&]{ from(text + "period 9 12 20 0 0"); }, "overlap");
    fails([&]{ from(text + "period 10 12 1 0 0"); }, "ambient");
    fails([&]{ from(text + "period 10 12 20 -1 0"); }, "charging");
    fails([&]{ from(text + "period 10 12 20 0 0 xx"); }, "trailing");
    fails([&]{ from(text + "ticket hot A 0 1 1 1 10 55"); }, "port");
    fails([&]{ from(text + "ticket hot L 0 1 1"); }, "missing");
    fails([&]{ from(text + "ticket bad? L 0 1 1 1 10 55"); }, "name");
    fails([&]{ from(text + "ticket hot L 0 11 1 1 10 55"); }, "window");
    fails([&]{ from(text + "ticket hot L 0 1 1 1 10 155"); }, "temperature");
    fails([&]{ from(text + "ticket hot L 0 1 1 0 10 55"); }, "amount");
    std::string line = "ticket hot L 0 1 1 1 10 55\n";
    fails([&]{ from(text + line + line); }, "duplicate");
    fails([&]{ from(text + "ticket hot L 0.1 1 1 10 55"); }, "invalid");
    auto q = from(text + line);
    CHECK(q.index("hot") == 0);
    fails([&]{ q.index("cold"); }, "unknown");
    CHECK(q.identity() != p.identity());
}

void noLoadReset() {
    Plan p = simple();
    p.slab.ceiling = 71;
    p.slab.reset = 65;
    p.slab.hold = 1;
    p.periods = {{0, 2, {20, 180, 0}}, {2, 10, {20, 0, 0}}};
    Shift shift(p);
    shift.advance(10);
    CHECK(shift.state().lock.latched);
    CHECK(shift.state().lock.trips == 1);
    near(shift.state().totals.charged, 0);
    near(shift.state().totals.offered, 6);
    CHECK(shift.state().totals.blocked == 10);
    CHECK(shift.state().bills.empty());
    near(shift.state().temperatures.front(), 70);
}

void queue() {
    auto p = simple();
    p.orders = {request("Z"), request("A"), request("B")};
    p.orders[2].until = 2;
    p.orders[2].kWh = 0.5;
    p.orders[1].kWh = 2;
    Shift shift(p);
    Decision d = shift.preview();
    near(d.grants[2].power, 30);
    near(d.grants[1].power, 90);
    CHECK(d.grants[0].reason == Reason::pump);
    CHECK(shift.state().cursor == 0);
    shift.advance(1);
    near(shift.state().bills[2].received, 0.5);
    CHECK(shift.state().bills[2].filledAt == 1);
    d = shift.preview();
    CHECK(d.grants[2].reason == Reason::complete);
    near(d.grants[0].power, 90);
    near(d.grants[1].power, 30);
    shift.advance(10);
    const auto& a = shift.state().bills[0];
    CHECK(a.longestGap == 1);
    CHECK(a.gapEnd == 1);
    near(a.received, 8);
    near(shift.state().totals.sent, 10.5);
    CHECK(a.status(p.orders[0], 10) == "filled");
    fails([&]{ shift.preview(); }, "ended");
}

void priority() {
    auto p = simple();
    p.orders = {request("A"), request("Z", Port::right)};
    p.orders[1].rank = 0;
    p.orders[0].until = 1;
    Shift shift(p);
    CHECK(shift.preview().take.right == 120);
    shift.advance(1);
    CHECK(shift.state().bills[0].status(p.orders[0], 1) == "short");
    CHECK(shift.preview().grants[0].reason == Reason::closed);
    CHECK(shift.state().bills[0].constrained == 1);
}

void redirect() {
    auto p = simple();
    p.orders = {request("A"), request("B", Port::right)};
    p.orders[0].grade = 69;
    Shift shift(p);
    const auto d = shift.preview();
    CHECK(d.attempts == 2);
    CHECK(d.grants[0].reason == Reason::rebound);
    CHECK(d.grants[1].reason == Reason::supply);
    near(d.take.right, 120);
    near(d.field.end.front(), 70);
    near(d.field.end.back(), 66);
    shift.advance(1);
    near(shift.state().bills[0].received, 0);
    near(shift.state().bills[1].received, 2);
    near(shift.state().totals.sent, 2);
    CHECK(shift.state().totals.retries == 1);
    CHECK(shift.state().bills[0].unavailable == 1);
}

void interlock() {
    auto p = simple();
    p.slab.ceiling = 71;
    p.slab.reset = 70;
    p.slab.hold = 2;
    p.periods = {{0,1,{20,120,0}}, {1,2,{20,30,0}}, {2,10,{20,60,0}}};
    p.orders = {request("flow")};
    Shift shift(p);
    Decision d = shift.preview();
    CHECK(d.trip && d.next.latched);
    near(d.accepted, 0);
    near(d.take.total(), 120);
    CHECK(d.next.releaseAt == 2);
    shift.advance(1);
    d = shift.preview();
    CHECK(!d.trip && d.next.latched);
    near(d.accepted, 0);
    shift.advance(2);
    d = shift.preview();
    CHECK(d.reset && !d.next.latched);
    near(d.accepted, 60);
    shift.advance(3);
    near(shift.state().totals.charged, 1);
    near(shift.state().totals.offered, 3.5);
    CHECK(shift.state().totals.blocked == 2);
    CHECK(shift.state().lock.trips == 1);
}

void floorTrial(const std::string& root) {
    Plan p = readPlan(root + "/limit.plan");
    Shift shift(p);
    auto a = shift.preview();
    CHECK(a.stage == 1);
    CHECK(a.attempts == 4);
    near(a.take.left, 60);
    shift.advance(1);
    auto b = shift.preview();
    CHECK(b.stage == 0 && b.attempts == 5);
    CHECK(b.grants[0].reason == Reason::floor);
    near(b.take.total(), 0);
    shift.advance(5);
    CHECK(shift.state().lock.trips == 1);
    CHECK(shift.state().lock.latched);
    near(shift.state().totals.sent, 1);
    CHECK(shift.state().bills[0].restricted == 4);
    CHECK(shift.preview().reset);
    shift.advance(15);
    CHECK(shift.state().totals.lowest >= 10 - tolerance);
    near(shift.state().totals.charged, 15);
}
}

int main(int, char** argv) {
    validation();
    noLoadReset();
    queue();
    priority();
    redirect();
    interlock();
    floorTrial(argv[1]);
}
