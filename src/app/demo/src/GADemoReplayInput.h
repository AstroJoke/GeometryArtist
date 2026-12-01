#pragma once
#include <filesystem>
#include <stop_token>
#include <string>
// Private file input for application replay formats.
namespace ga::demo
{
void checkReplayCancelled(std::stop_token token);
std::string readReplayText(const std::filesystem::path& path, std::size_t maximumBytes, std::stop_token token);
} // namespace ga::demo
