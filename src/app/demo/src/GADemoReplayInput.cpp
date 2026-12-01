#include "GADemoReplayInput.h"

#include <array>
#include <fstream>
#include <stdexcept>
namespace ga::demo
{
namespace
{
constexpr std::size_t ReadChunkBytes = 64 * 1024;
void require(bool ok, const char* message)
{
    if (!ok)
        throw std::invalid_argument(message);
}
} // namespace
void checkReplayCancelled(std::stop_token token)
{
    if (token.stop_requested())
        throw std::runtime_error("Replay input cancelled");
}
std::string readReplayText(const std::filesystem::path& path, std::size_t maximumBytes, std::stop_token token)
{
    checkReplayCancelled(token);
    require(std::filesystem::is_regular_file(path), "Replay input must be a regular file");
    require(std::filesystem::file_size(path) <= maximumBytes, "Replay exceeds byte budget");
    std::ifstream in(path, std::ios::binary);
    require(bool(in), "Cannot open replay file");
    std::string text;
    std::array<char, ReadChunkBytes> chunk;
    for (;;)
    {
        checkReplayCancelled(token);
        in.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
        const auto count = static_cast<std::size_t>(in.gcount());
        require(count <= maximumBytes - text.size(), "Replay exceeds byte budget");
        text.append(chunk.data(), count);
        require(!in.bad() && (!in.fail() || in.eof()), "Cannot read replay file");
        if (in.eof())
            break;
    }
    checkReplayCancelled(token);
    return text;
}
} // namespace ga::demo
