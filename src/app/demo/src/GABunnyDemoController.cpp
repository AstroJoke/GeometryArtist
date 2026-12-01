#include "GABunnyDemoController.h"

#include <exception>
#include <utility>

GABunnyDemoController::GABunnyDemoController(GASpatialPreviewSession& preview, ga::session::Wakeup wakeup)
    : preview_(preview)
    , planning_({1}, std::move(wakeup))
{
}

GABunnyDemoController::~GABunnyDemoController()
{
    cancel();
    // The queue joins its worker before the controller's other members are destroyed.
}

bool GABunnyDemoController::start(std::filesystem::path target, GABunnyDemoSettings settings)
{
    if (active() || preview_.pending())
        return false;
    if (settings.partitionDepth > GABunnyDemoSettings::MaximumPartitionDepth)
    {
        error_ = "Unsupported Bunny partition depth";
        return false;
    }
    auto job = std::make_shared<GAMeshCarvingRecipe>();
    cancellation_ = std::stop_source{};
    ga::session::Operation operation;
    operation.compute = [job, target = std::move(target), policy = settings.policy, token = cancellation_.get_token()]
    {
        *job = gaMeshCarvingRecipe(target, policy, token);
    };
    operation.complete = [this, job](const ga::session::StepCompletion& done)
    {
        if (phase_ != Phase::Planning)
            return;
        phase_ = Phase::Idle;
        try
        {
            if (done.error)
                std::rethrow_exception(done.error);
            if (done.status != ga::session::StepStatus::Published || job->cancelled)
                return;
            if (!preview_.load(job->stock))
            {
                error_ = "Bunny stock load rejected";
                return;
            }
            statistics_ = job->statistics;
            recipe_ = std::move(*job);
            phase_ = Phase::Loading;
        }
        catch (const std::exception& error)
        {
            error_ = error.what();
        }
        catch (...)
        {
            error_ = "Unknown Bunny planning failure";
        }
    };
    if (!planning_.submit(std::move(operation)))
        return false;
    partitionDepth_ = settings.partitionDepth;
    statistics_ = {};
    error_.clear();
    phase_ = Phase::Planning;
    return true;
}

void GABunnyDemoController::advance()
{
    planning_.poll();
    if (phase_ == Phase::Idle || phase_ == Phase::Planning || preview_.pending())
        return;
    if (phase_ != Phase::Cancelling)
        error_ = preview_.error();
    if (error_.empty() && phase_ == Phase::Loading && partitionDepth_ > 0)
    {
        if (preview_.subdivide(partitionDepth_))
        {
            phase_ = Phase::Partitioning;
            return;
        }
        error_ = "Bunny partition rejected";
    }
    else if (error_.empty() && (phase_ == Phase::Loading || phase_ == Phase::Partitioning))
    {
        if (preview_.runPoses(recipe_.operand, std::move(recipe_.motion)))
        {
            phase_ = Phase::Cutting;
            return;
        }
        error_ = "Bunny operations rejected";
    }
    phase_ = Phase::Idle;
    recipe_ = {};
}

void GABunnyDemoController::cancel()
{
    if (phase_ == Phase::Planning)
    {
        // Invalidate even a finished recipe whose completion is still waiting for the owner.
        phase_ = Phase::Idle;
        cancellation_.request_stop();
        planning_.cancel();
    }
    else if (phase_ != Phase::Idle && phase_ != Phase::Cancelling)
    {
        phase_ = Phase::Cancelling;
        preview_.cancel();
    }
}
