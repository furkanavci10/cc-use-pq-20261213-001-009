#pragma once
#include "shift/account.hpp"
#include <filesystem>

namespace heat {
std::string encode(const Plan& plan, const State& state);
State decode(const Plan& plan, const std::string& text);
State load(const Plan& plan, const std::filesystem::path& path);
void save(const Plan& plan, const State& state, const std::filesystem::path& path);
}
