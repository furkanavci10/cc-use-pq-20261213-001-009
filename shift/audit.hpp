#pragma once
#include "shift/run.hpp"

namespace heat {
struct ErrorRecord {
    double absolute = 0;
    int minute = 0;
    int node = 0;
    void observe(double error, int at, int index);
};

// Audit the executed power sequence against the continuum solution.
class Witness {
public:
    explicit Witness(const Plan& plan);
    void observe(const Decision& d, const State& state);
    const ErrorRecord& fieldError() const { return field_; }
    const ErrorRecord& boundaryError() const { return boundary_; }
    const ErrorRecord& portError() const { return port_; }
    double peakRms() const { return rms_; }
    double lossError() const { return lossError_; }
    int minutes() const { return minute_; }
    double expected(double x) const;
private:
    Slab slab_;
    long double mean_;
    long double tilt_;
    long double bow_;
    long double loss_ = 0;
    int minute_ = 0;
    ErrorRecord field_;
    ErrorRecord boundary_;
    ErrorRecord port_;
    double rms_ = 0;
    double lossError_ = 0;
};

struct Outage {
    std::string id;
    int from;
    int until;
    int temperature;
    int capacity;
    int floor;
};

class Interruptions {
public:
    explicit Interruptions(const Plan& plan);
    std::vector<Outage> observe(const Decision& d);
    std::vector<Outage> close();
private:
    std::vector<Outage> open_;
    int last_ = -1;
    void flush(Outage& gap, std::vector<Outage>& result);
};
}
