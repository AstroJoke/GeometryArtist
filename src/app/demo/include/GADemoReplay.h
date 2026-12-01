#pragma once
#include "GACuttingDemoController.h"

#include <stop_token>
#include <string>
#include <string_view>

inline constexpr std::size_t GAMaximumDemoReplayBytes = 64 * 1024 * 1024;
inline constexpr std::size_t GAMaximumDemoReplayOperations = 100'000;

// Schema 1 stores the stock, cutter and ordered world-space inputs needed to repeat a run.
std::string gaDemoReplay(const GACuttingDemoRecipe& recipe);
GACuttingDemoRecipe gaReadDemoReplay(std::string_view text, std::stop_token token = {});
