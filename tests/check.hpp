#pragma once
#include "shift/archive.hpp"
#include "shift/report.hpp"
#include "brick/reserve.hpp"
#include <sstream>
#include <stdexcept>
#include <iostream>
#include <cmath>
#include <algorithm>

using namespace heat;

inline void check(bool value, const char* expr, int line) {
    if (!value)
        throw std::runtime_error(std::to_string(line) + ": " + expr);
}
#define CHECK(expr) check((expr), #expr, __LINE__)

inline void near(double a, double b, double epsilon = 1e-9) {
    if (!(std::abs(a-b) <= epsilon)) {
        std::ostringstream message;
        message.precision(16);
        message << "expected " << b << " measured " << a << " budget " << epsilon;
        throw std::runtime_error(message.str());
    }
}

template<class F>
void fails(F action, const std::string& message) {
    try {
        action();
    } catch (const std::exception& e) {
        if (std::string(e.what()).find(message) != std::string::npos) return;
        throw;
    }
    throw std::runtime_error("missing error: " + message);
}

inline Plan simple() {
    Plan p;
    p.slab.capacity = 1;
    p.slab.diffusion = 0;
    p.slab.leakage = 0;
    p.slab.pump = 120;
    p.periods = {{0, 10, {20, 0, 0}}};
    return p;
}

inline Ticket request(std::string id, Port port = Port::left) {
    return {id, port, 0, 10, 1, 8, 120, 30};
}

inline Plan from(const std::string& data) {
    std::istringstream in(data);
    return parse(in);
}
