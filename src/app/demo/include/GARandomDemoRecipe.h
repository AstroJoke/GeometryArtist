#pragma once
#include "GARandomDemoSettings.h"
#include "GASpatialPreviewSession.h"

#include <filesystem>
#include <stop_token>
#include <string>
#include <string_view>

struct GARandomDemoRecipe
{
    GARandomDemoSettings settings;
    std::shared_ptr<const GADataObject> stock, operand;
    GASpatialPreviewMotion motion;
};

GARandomDemoRecipe gaRandomDemoRecipe(GARandomDemoSettings settings = {});

inline constexpr std::size_t GAMaximumRandomReplayBytes = 16 * 1024 * 1024;
// The replay stores the original meshes and absolute poses of the entire accepted run.
std::string gaRandomDemoReplay(const GARandomDemoRecipe& recipe);
GARandomDemoRecipe gaReadRandomDemoReplay(std::string_view text, std::stop_token token = {});
GARandomDemoRecipe gaReadRandomDemoReplayFile(const std::filesystem::path& path, std::stop_token token = {});
