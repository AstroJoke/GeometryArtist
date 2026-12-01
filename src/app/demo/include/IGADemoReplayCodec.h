#pragma once

#include <stop_token>
#include <string>
#include <string_view>

struct GACuttingDemoRecipe;

class IGADemoReplayCodec
{
public:
    virtual ~IGADemoReplayCodec() = default;
    virtual std::string encode(const GACuttingDemoRecipe& recipe) const = 0;
    virtual GACuttingDemoRecipe decode(std::string_view text, std::stop_token token = {}) const = 0;
};
