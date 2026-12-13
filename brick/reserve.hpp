#pragma once
#include "brick/field.hpp"

namespace heat {
struct Pocket {
    double begin;
    double end;
    double excess;
    double peak;
    double position;
};

std::vector<Pocket> pockets(const Slab& spec, const Field& field, double threshold);
}
