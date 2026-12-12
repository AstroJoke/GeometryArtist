#pragma once
#include "GACuttingDemoController.h"
#include "IGADemoReplayCodec.h"
#include "GALegacyPoseCsv.h"
#include <filesystem>

class GADemoReplayWorkflow
{
public:
    // The composition root keeps the codec initialized until every replay worker has joined.
    explicit GADemoReplayWorkflow(const IGADemoReplayCodec& codec) : codec_(codec) {}
    std::string save(const IGADemoRun& run) const;
    bool start(std::string_view text, GACuttingDemoController& execution) const;

    bool startFile(std::filesystem::path path, GACuttingDemoController& execution,
                   std::filesystem::path legacyPoses = {},
                   GALegacyPoseReplayMode mode = GALegacyPoseReplayMode::StaticCuts) const;

private:
    const IGADemoReplayCodec& codec_;
};
