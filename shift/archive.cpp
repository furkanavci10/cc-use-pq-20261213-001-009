#include "shift/archive.hpp"
#include <fstream>
#include <sstream>
#include <iomanip>
#include <stdexcept>
#include <atomic>
#include <chrono>
#include <random>

namespace heat {
namespace fs = std::filesystem;
namespace {
void expect(std::istream& in, const std::string& name) {
    std::string actual;
    if (!(in >> actual) || actual != name)
        throw std::runtime_error("checkpoint: expected " + name);
}

void writeBill(std::ostream& out, const std::string& id, const Account& a) {
    out << "bill " << id << ' ' << a.received << ' ' << a.weakest
        << ' ' << a.firstSupply << ' ' << a.lastSupply << ' ' << a.filledAt
        << ' ' << a.served << ' ' << a.unavailable << ' ' << a.constrained
        << ' ' << a.restricted << ' ' << a.currentGap << ' ' << a.longestGap
        << ' ' << a.gapEnd << '\n';
}

Account readBill(std::istream& in, const Ticket& ticket) {
    expect(in, "bill");
    expect(in, ticket.id);
    Account a;
    if (!(in >> a.received >> a.weakest >> a.firstSupply >> a.lastSupply
          >> a.filledAt >> a.served >> a.unavailable >> a.constrained
          >> a.restricted >> a.currentGap >> a.longestGap >> a.gapEnd))
        throw std::runtime_error("checkpoint: malformed ticket");
    return a;
}

std::string payload(const std::string& text) {
    auto at = text.rfind("\nchecksum ");
    if (at == std::string::npos)
        throw std::runtime_error("checkpoint: missing footer");
    std::string body = text.substr(0, at + 1);
    if (text.substr(at + 1) != "checksum " + digest(body) + "\n")
        throw std::runtime_error("checkpoint: damaged payload");
    return body;
}

fs::path staging(const fs::path& target) {
    static std::atomic<unsigned> sequence{0};
    const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
    std::ostringstream suffix;
    suffix << ".stage-" << std::hex << tick << '-' << std::random_device{}()
           << '-' << sequence++ << ".part";
    return fs::path(target.string() + suffix.str());
}
}

std::string encode(const Plan& plan, const State& s) {
    s.verify(plan);
    std::ostringstream out;
    out << std::setprecision(17);
    out << "BRICKSHIFT 1 " << plan.identity() << '\n';
    out << "cursor " << s.cursor << ' ' << s.lock.latched << ' '
        << s.lock.releaseAt << ' ' << s.lock.trips << '\n';
    const auto& b = s.totals;
    out << "balance " << b.opening << ' ' << b.offered << ' ' << b.charged
        << ' ' << b.lost << ' ' << b.sent << ' ' << b.highest << ' ' << b.lowest
        << ' ' << b.peakMinute << ' ' << b.peakNode << ' ' << b.blocked
        << ' ' << b.curtailed << ' ' << b.retries << '\n';
    out << "profile " << s.temperatures.size();
    for (double t : s.temperatures) out << ' ' << t;
    out << '\n';
    for (size_t i = 0; i < s.bills.size(); ++i)
        writeBill(out, plan.orders[i].id, s.bills[i]);
    const std::string body = out.str();
    return body + "checksum " + digest(body) + "\n";
}

State decode(const Plan& plan, const std::string& text) {
    std::istringstream in(payload(text));
    expect(in, "BRICKSHIFT");
    expect(in, "1");
    expect(in, plan.identity());
    State s;
    expect(in, "cursor");
    in >> s.cursor >> s.lock.latched >> s.lock.releaseAt >> s.lock.trips;
    expect(in, "balance");
    auto& b = s.totals;
    in >> b.opening >> b.offered >> b.charged >> b.lost >> b.sent
       >> b.highest >> b.lowest >> b.peakMinute >> b.peakNode >> b.blocked
       >> b.curtailed >> b.retries;
    expect(in, "profile");
    expect(in, std::to_string(plan.slab.cells + 1));
    s.temperatures.resize(plan.slab.cells + 1);
    for (double& t : s.temperatures)
        if (!(in >> t)) throw std::runtime_error("checkpoint: truncated temperature");
    for (const auto& ticket : plan.orders)
        s.bills.push_back(readBill(in, ticket));
    std::string extra;
    if (in >> extra) throw std::runtime_error("checkpoint: unexpected record");
    s.verify(plan);
    if (encode(plan, s) != text)
        throw std::runtime_error("checkpoint: noncanonical state");
    return s;
}

State load(const Plan& plan, const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("cannot open checkpoint");
    std::string data;
    char buffer[4096];
    while (file.read(buffer, sizeof buffer) || file.gcount()) {
        data.append(buffer, static_cast<size_t>(file.gcount()));
        if (data.size() > 1048576)
            throw std::runtime_error("checkpoint larger than 1 MiB");
    }
    if (!file.eof() || file.bad())
        throw std::runtime_error("checkpoint read error");
    return decode(plan, data);
}

void save(const Plan& plan, const State& state, const fs::path& path) {
    const std::string data = encode(plan, state);
    const fs::path temp = staging(path);
    try {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out.exceptions(std::ios::failbit | std::ios::badbit);
        out << data;
        out.close();
        if (encode(plan, load(plan, temp)) != data)
            throw std::runtime_error("checkpoint write verification failed");
        fs::rename(temp, path);
    } catch (...) {
        std::error_code ignored;
        fs::remove(temp, ignored);
        throw;
    }
}
}
