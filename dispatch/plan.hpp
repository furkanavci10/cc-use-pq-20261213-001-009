#pragma once
#include "brick/field.hpp"
#include <string>
#include <istream>
#include <cstdint>

namespace heat {
struct Ticket {
    std::string id;
    Port port;
    int first;
    int until;
    int rank;
    double kWh;
    double maxPower;
    double grade;
    bool active(int minute) const;
};

struct Period {
    int first;
    int until;
    Weather air;
};

struct Plan {
    Slab slab;
    double base = 70;
    double slope = 0;
    double bow = 0;
    std::vector<Period> periods;
    std::vector<Ticket> orders;
    int duration() const;
    Weather at(int minute) const;
    void validate() const;
    std::string canonical() const;
    std::string identity() const;
    size_t index(const std::string& id) const;
};
Plan parse(std::istream& input);
Plan readPlan(const std::string& path);
std::string digest(const std::string& data);
std::string portName(Port port);
}
