#pragma once
#include "IGAAssembly.h"
#include "IGADemoReplayCodec.h"

class GADemoReplayAssembly : public IGAAssembly<IGADemoReplayCodec>
{
public:
    bool init() override;
    void shutdown() noexcept override;
    bool isInitialized() const noexcept override;
    std::string encode(const GACuttingDemoRecipe& recipe) const override;
    GACuttingDemoRecipe decode(std::string_view text, std::stop_token token = {}) const override;

private:
    bool initialized_ = false;
};
