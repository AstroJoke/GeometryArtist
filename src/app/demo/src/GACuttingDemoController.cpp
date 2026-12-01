#include "GACuttingDemoController.h"

#include <exception>
#include <utility>

bool GACuttingDemoController::start(const std::function<GACuttingDemoRecipe()>& makeRecipe)
{
    if (active() || preview_.pending())
        return false;
    const auto begun = GADemoRunRecorder::Clock::now();
    try
    {
        auto recipe = makeRecipe();
        if (!recipe.stock || !recipe.operand || recipe.partitionDepth > MaximumPartitionDepth)
        {
            error_ = "Invalid cutting demo recipe";
            return false;
        }
        auto accepted = std::make_unique<const GACuttingDemoRecipe>(recipe);
        const auto loading = GADemoRunRecorder::Clock::now();
        if (!preview_.load(recipe.stock))
        {
            error_ = "Cutting demo stock load rejected";
            return false;
        }
        accepted_ = std::move(accepted);
        recorder_.start(std::move(recipe.metadata), GADemoRunStage::Recipe, begun);
        recorder_.enter(GADemoRunStage::Loading, loading);
        recipe_ = std::move(recipe);
        phase_ = Phase::Loading;
        error_.clear();
        return true;
    }
    catch (const std::exception& error)
    {
        error_ = error.what();
        return false;
    }
}
void GACuttingDemoController::advance()
{
    if (!active() || preview_.pending())
        return;
    error_ = preview_.error();
    if (error_.empty() && phase_ == Phase::Loading && recipe_.partitionDepth)
    {
        if (preview_.subdivide(recipe_.partitionDepth))
        {
            phase_ = Phase::Partitioning;
            recorder_.enter(GADemoRunStage::Partitioning);
            return;
        }
        error_ = "Cutting demo prepartition rejected";
    }
    else if (error_.empty() && (phase_ == Phase::Loading || phase_ == Phase::Partitioning))
    {
        if (preview_.runPoses(recipe_.operand, std::move(recipe_.motion)))
        {
            phase_ = Phase::Cutting;
            recorder_.enter(GADemoRunStage::Cutting);
            return;
        }
        error_ = "Cutting demo placements rejected";
    }
    auto status = GADemoRunStatus::Completed;
    if (phase_ == Phase::Cancelling)
        status = GADemoRunStatus::Cancelled;
    else if (!error_.empty())
        status = GADemoRunStatus::Failed;
    recorder_.settle(preview_, status, error_);
    phase_ = Phase::Idle;
    recipe_ = {};
}
void GACuttingDemoController::cancel()
{
    if (!active())
        return;
    phase_ = Phase::Cancelling;
    preview_.cancel();
}
