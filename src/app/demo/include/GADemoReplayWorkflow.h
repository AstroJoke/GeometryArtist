#pragma once
#include "GACuttingDemoController.h"
#include "IGADemoReplayCodec.h"

class GADemoReplayWorkflow
{
public:
    // The composition root keeps the codec initialized for the workflow's lifetime.
    explicit GADemoReplayWorkflow(const IGADemoReplayCodec& codec) : codec_(codec) {}
    std::string save(const IGADemoRun& run) const;
    bool start(std::string_view text, GACuttingDemoController& execution) const;

private:
    const IGADemoReplayCodec& codec_;
};
