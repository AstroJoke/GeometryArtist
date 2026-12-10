#pragma once
#include "GACuttingDemoController.h"

#include <stop_token>
#include <string>
#include <string_view>

inline constexpr std::size_t GAMaximumDemoReplayBytes = 64 * 1024 * 1024;
inline constexpr std::size_t GAMaximumDemoReplayOperations = 100'000;

// Endpoint sweeps use v3 or the applicable precision format (v4/v5).
std::string gaDemoReplay(const GACuttingDemoRecipe& recipe);
GACuttingDemoRecipe gaReadDemoReplay(std::string_view text, std::stop_token token = {});
