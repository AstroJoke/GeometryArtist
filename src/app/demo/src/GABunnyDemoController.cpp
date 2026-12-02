#include "GABunnyDemoController.h"

#include <exception>
#include <utility>

namespace
{
GADemoRunMetadata gaBunnyDemoMetadata(const std::filesystem::path& target, const GABunnyDemoSettings& settings)
{
    const auto targetUtf8 = target.u8string();
    const auto& p = settings.policy;
    return {"bunny",
            {{"partition_depth", std::uint64_t(settings.partitionDepth)},
             {"orientation", std::string(p.orientation == GACarvingOrientation::ThreeAxes ? "three_axes"
                                         : p.orientation == GACarvingOrientation::FixedZ  ? "fixed_z"
                                                                                          : "invalid")},
             {"cut_during_reorientation", p.cutDuringReorientation},
             {"maximum_rotation_step_degrees", p.maximumRotationStepDegrees},
             {"tool_radius", p.toolRadius},
             {"tool_height", p.toolHeight},
             {"lateral_pitch", p.lateralPitch},
             {"layer_pitch", p.layerPitch},
             {"tool_segments", std::uint64_t(p.toolSegments)},
             {"stock_input_denominator", std::uint64_t(p.stockPrecision.coordinateDenominator)},
             {"operand_input_denominator", std::uint64_t(p.sourcePrecision.coordinateDenominator)},
             {"translation_input_denominator", std::uint64_t(p.posePrecision.translationDenominator)},
             {"quaternion_input_denominator", std::uint64_t(p.posePrecision.quaternionDenominator)},
             {"maximum_grid_points", std::uint64_t(p.maximumGridPoints)},
             {"maximum_operations", std::uint64_t(p.maximumOperations)},
             {"maximum_sweep_refinements", std::uint64_t(p.maximumSweepRefinements)},
             {"target_path", std::string(targetUtf8.begin(), targetUtf8.end())}}};
}
} // namespace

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
    const auto begun = GADemoRunRecorder::Clock::now();
    auto metadata = gaBunnyDemoMetadata(target, settings);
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
            {
                const bool cancelled = done.status == ga::session::StepStatus::Cancelled || job->cancelled;
                recorder_.finish(cancelled ? GADemoRunStatus::Cancelled : GADemoRunStatus::Failed);
                return;
            }
            recorder_.planningStatistics({{"tested_positions", std::uint64_t(job->statistics.testedPositions)},
                                          {"target_faces", std::uint64_t(job->statistics.targetFaces)},
                                          {"translation_sweeps", std::uint64_t(job->statistics.translationSweeps)},
                                          {"rejected_sweeps", std::uint64_t(job->statistics.rejectedSweeps)},
                                          {"rotation_cuts", std::uint64_t(job->statistics.rotationCuts)},
                                          {"non_cutting_turns", std::uint64_t(job->statistics.nonCuttingTurns)},
                                          {"protection_radius", job->statistics.protectionRadius},
                                          {"worker_planning_ms", job->statistics.planningMilliseconds}});
            auto accepted = std::make_unique<const GACuttingDemoRecipe>(
                GACuttingDemoRecipe{job->stock, job->operand, job->motion, partitionDepth_, recorder_.report().metadata,
                                    job->stockPrecision});
            const auto loading = GADemoRunRecorder::Clock::now();
            if (!preview_.load(job->stock, job->stockPrecision))
            {
                error_ = "Bunny stock load rejected";
                recorder_.finish(GADemoRunStatus::Failed, error_);
                return;
            }
            accepted_ = std::move(accepted);
            statistics_ = job->statistics;
            recipe_ = std::move(*job);
            recorder_.enter(GADemoRunStage::Loading, loading);
            phase_ = Phase::Loading;
        }
        catch (const std::exception& error)
        {
            error_ = error.what();
            recorder_.finish(GADemoRunStatus::Failed, error_);
        }
        catch (...)
        {
            error_ = "Unknown Bunny planning failure";
            recorder_.finish(GADemoRunStatus::Failed, error_);
        }
    };
    if (!planning_.submit(std::move(operation)))
        return false;
    recorder_.start(std::move(metadata), GADemoRunStage::Planning, begun);
    accepted_.reset();
    partitionDepth_ = settings.partitionDepth;
    statistics_ = {};
    error_.clear();
    phase_ = Phase::Planning;
    return true;
}

void GABunnyDemoController::advance()
{
    planning_.poll();
    if (phase_ == Phase::Idle || phase_ == Phase::Planning || planning_.pending() || preview_.pending())
        return;
    if (phase_ != Phase::Cancelling)
        error_ = preview_.error();
    if (error_.empty() && phase_ == Phase::Loading && partitionDepth_ > 0)
    {
        if (preview_.subdivide(partitionDepth_))
        {
            phase_ = Phase::Partitioning;
            recorder_.enter(GADemoRunStage::Partitioning);
            return;
        }
        error_ = "Bunny partition rejected";
    }
    else if (error_.empty() && (phase_ == Phase::Loading || phase_ == Phase::Partitioning))
    {
        if (preview_.runPoses(recipe_.operand, std::move(recipe_.motion)))
        {
            phase_ = Phase::Cutting;
            recorder_.enter(GADemoRunStage::Cutting);
            return;
        }
        error_ = "Bunny operations rejected";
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

void GABunnyDemoController::cancel()
{
    if (phase_ == Phase::Planning)
    {
        // Invalidate even a finished recipe whose completion is still waiting for the owner.
        phase_ = Phase::Cancelling;
        cancellation_.request_stop();
        planning_.cancel();
    }
    else if (phase_ != Phase::Idle && phase_ != Phase::Cancelling)
    {
        phase_ = Phase::Cancelling;
        preview_.cancel();
    }
}
