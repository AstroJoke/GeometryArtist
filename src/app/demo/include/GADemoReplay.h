#pragma once
#include "GACuttingDemoController.h"

#include <stop_token>
#include <string>
#include <string_view>

inline constexpr std::size_t GAMaximumDemoReplayBytes = 64 * 1024 * 1024;
inline constexpr std::size_t GAMaximumDemoReplayOperations = 100'000;

// All-cut recipes with default precision retain the original v1 representation.
std::string gaDemoReplay(const GACuttingDemoRecipe& recipe);
GACuttingDemoRecipe gaReadDemoReplay(std::string_view text, std::stop_token token = {});
