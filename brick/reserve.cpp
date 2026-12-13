#include "brick/reserve.hpp"
#include <cmath>
#include <stdexcept>
#include <algorithm>

namespace heat {
std::vector<Pocket> pockets(const Slab& spec, const Field& field, double threshold) {
    Brick(spec).read(field);
    if (!std::isfinite(threshold))
        throw std::invalid_argument("invalid reserve threshold");
    std::vector<Pocket> result;
    const double dx = 1.0 / spec.cells;
    for (int j = 0; j < spec.cells; ++j) {
        const double a = field[j] - threshold;
        const double b = field[j+1] - threshold;
        if (a <= 0 && b <= 0) continue;
        double from = j * dx;
        double to = (j+1) * dx;
        if (a < 0) from += dx * (-a / (b - a));
        if (b < 0) to -= dx * (-b / (a - b));
        const double height = (std::max(0.0, a) + std::max(0.0, b)) / 2;
        const double amount = spec.capacity * (to - from) * height;
        const int peak = a >= b ? j : j+1;
        if (result.empty() || a <= 0) {
            result.push_back({from, to, amount, field[peak], peak * dx});
        } else {
            Pocket& last = result.back();
            last.end = to;
            last.excess += amount;
            if (field[peak] > last.peak) {
                last.peak = field[peak];
                last.position = peak * dx;
            }
        }
    }
    return result;
}
}
