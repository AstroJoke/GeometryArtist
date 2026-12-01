#pragma once

struct GACuttingDemoRecipe;
struct GADemoRunReport;

// Both views belong to the same controller and are queried on its owner thread.
class IGADemoRun
{
public:
    virtual ~IGADemoRun() = default;
    virtual const GACuttingDemoRecipe* acceptedRecipe() const noexcept = 0;
    virtual const GADemoRunReport& report() const noexcept = 0;
};
