#pragma once
#include <vector>
#include <cstddef>

namespace heat {
using Field = std::vector<double>;

struct Slab {
    int cells = 32;
    double capacity = 10;
    double diffusion = 0.025;
    double leakage = 0.02;
    double floor = 10;
    double ceiling = 125;
    double reset = 115;
    int hold = 3;
    double pump = 300;
};

struct Weather {
    double room = 20;
    double power = 0;
    double bias = 0;
};

struct Load {
    double left = 0;
    double right = 0;
    double total() const { return left + right; }
};

enum class Port { left, right };

struct Reading {
    double low;
    double high;
    double mean;
    double left;
    double right;
    int cold;
    int hot;
    double at(Port p) const;
};

struct Trace {
    Field end;
    double lowest;
    double highest;
    double leftMin;
    double rightMin;
    double loss;
    double residual;
    int substeps;
    int hotNode;
    double timeOfPeak;
    double guaranteed(Port p) const;
};

// Immutable geometry. All trial state is local to one integration.
class Brick {
public:
    explicit Brick(Slab slab);
    Field start(double base, double slope, double bow) const;
    Reading read(const Field& field) const;
    Trace evolve(const Field& from, Weather air, Load draw, double hours) const;
    double stored(const Field& field) const;
    const Slab& spec() const { return slab_; }
    double stableStep() const;
private:
    Slab slab_;
    Field cosine_;
    double dxRate_;
    void check(const Field& field) const;
    double derivative(const Field& t, const Field& input, double room, Field& rate) const;
};
} // namespace heat
