#include "GACuttingDemoController.h"

#include <exception>
#include <stdexcept>
#include <utility>

namespace
{
void validate(const GACuttingDemoRecipe& recipe)
{
    if (!recipe.stock || !recipe.operand || recipe.partitionDepth > GACuttingDemoController::MaximumPartitionDepth)
        throw std::invalid_argument("Invalid cutting demo recipe");
}

bool loadStock(GASpatialPreviewSession& preview, const GACuttingDemoRecipe& recipe)
{
    if (recipe.stockPrecision)
        return preview.load(recipe.stock, *recipe.stockPrecision);
    return preview.load(recipe.stock);
}
}

GACuttingDemoController::~GACuttingDemoController()
{
    cancellation_.request_stop();
    preparation_.cancel();
}

bool GACuttingDemoController::startBackground(std::function<GACuttingDemoRecipe(std::stop_token)> factory,
                                             GADemoRunMetadata metadata)
{
    if (active() || preview_.pending() || !factory)
        return false;
    struct Job
    {
        GACuttingDemoRecipe recipe;
        std::unique_ptr<const GACuttingDemoRecipe> snapshot;
    };
    auto job = std::make_shared<Job>();
    cancellation_ = std::stop_source{};
    ga::session::Operation operation;
    operation.compute = [job, factory = std::move(factory), token = cancellation_.get_token()]
    {
        job->recipe = factory(token);
        if (!token.stop_requested())
        {
            validate(job->recipe);
            job->snapshot = std::make_unique<const GACuttingDemoRecipe>(job->recipe);
        }
    };
    operation.complete = [this, job](const ga::session::StepCompletion& done)
    {
        if (phase_ != Phase::Preparing)
            return;
        try
        {
            if (done.error)
                std::rethrow_exception(done.error);
            if (done.status != ga::session::StepStatus::Published || !job->snapshot)
                throw std::runtime_error("Demo preparation did not complete");
            recorder_.metadata(std::move(job->recipe.metadata));
            const auto loading = GADemoRunRecorder::Clock::now();
            if (!loadStock(preview_, job->recipe))
                throw std::runtime_error("Prepared demo stock load rejected");
            accepted_ = std::move(job->snapshot);
            recipe_ = std::move(job->recipe);
            phase_ = Phase::Loading;
            recorder_.enter(GADemoRunStage::Loading, loading);
            return;
        }
        catch (const std::exception& error)
        {
            error_ = error.what();
        }
        catch (...)
        {
            error_ = "Unknown demo preparation failure";
        }
        phase_ = Phase::Idle;
        recorder_.finish(GADemoRunStatus::Failed, error_);
    };
    const auto begun = GADemoRunRecorder::Clock::now();
    if (!preparation_.submit(std::move(operation)))
        return false;
    recorder_.start(std::move(metadata), GADemoRunStage::Recipe, begun);
    accepted_.reset();
    error_.clear();
    phase_ = Phase::Preparing;
    return true;
}

bool GACuttingDemoController::start(const std::function<GACuttingDemoRecipe()>& makeRecipe)
{
    if (active() || preview_.pending())
        return false;
    const auto begun = GADemoRunRecorder::Clock::now();
    try
    {
        auto recipe = makeRecipe();
        validate(recipe);
        auto accepted = std::make_unique<const GACuttingDemoRecipe>(recipe);
        const auto loading = GADemoRunRecorder::Clock::now();
        if (!loadStock(preview_, recipe))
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
    preparation_.poll();
    if (!active() || phase_ == Phase::Preparing || preparation_.pending() || preview_.pending())
        return;
    if (phase_ != Phase::Cancelling)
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
    cancellation_.request_stop();
    preparation_.cancel();
    preview_.cancel();
}
