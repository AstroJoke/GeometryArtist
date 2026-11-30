#include "GASpatialPreviewSession.h"

#include "GASpatialDisplayScheduler.h"

#include <algorithm>
#include <stdexcept>
#include <thread>
#include <utility>

namespace
{
constexpr std::size_t ImportQueueLimit = 1;
struct ImportJob
{
    bool replace = false;
    GASpatialGeometryResult result;
};

std::optional<ga::spatial_scene::Bounds> sceneBounds(const GASpatialBooleanSession& scene)
{
    std::optional<ga::spatial_scene::Bounds> result;
    for (auto id : scene.ids())
    {
        const auto bounds = scene.get(id)->object.bounds;
        if (!result)
            result = bounds;
        else
            for (std::size_t axis = 0; axis < bounds.min.size(); ++axis)
            {
                result->min[axis] = std::min(result->min[axis], bounds.min[axis]);
                result->max[axis] = std::max(result->max[axis], bounds.max[axis]);
            }
    }
    return result;
}
} // namespace

class GASpatialPreviewSession::Impl
{
public:
    Impl(std::shared_ptr<const IGASpatialGeometryBackend> b, GASpatialSessionPolicy p, ga::session::Wakeup w)
        : backend(std::move(b))
        , policy(p)
        , wakeup(std::move(w))
        , scene(makeScene())
        , display(std::make_unique<GASpatialDisplayScheduler>(*scene, wakeup))
        , imports({ImportQueueLimit}, wakeup)
    {
    }
    std::unique_ptr<GASpatialBooleanSession> makeScene() const
    {
        return std::make_unique<GASpatialBooleanSession>(backend, policy, wakeup);
    }
    const std::thread::id owner = std::this_thread::get_id();
    std::shared_ptr<const IGASpatialGeometryBackend> backend;
    GASpatialSessionPolicy policy;
    ga::session::Wakeup wakeup;
    std::unique_ptr<GASpatialBooleanSession> scene;
    std::unique_ptr<GASpatialDisplayScheduler> display;
    std::unique_ptr<GASpatialBooleanSession> replacementScene;
    std::unique_ptr<GASpatialDisplayScheduler> replacementDisplay;
    std::shared_ptr<ImportJob> imported;
    std::string error;
    std::optional<ga::spatial_scene::Bounds> publishedBounds;
    ga::session::TaskQueue imports;
    void notify() const noexcept
    {
        try
        {
            if (wakeup)
                wakeup();
        }
        catch (...)
        {
        }
    }
    void check() const
    {
        if (owner != std::this_thread::get_id())
            throw std::logic_error("Spatial preview owner thread required");
    }
};
GASpatialPreviewSession::GASpatialPreviewSession(std::shared_ptr<const IGASpatialGeometryBackend> backend,
                                                 GASpatialSessionPolicy policy, ga::session::Wakeup wakeup)
    : impl_(std::make_unique<Impl>(std::move(backend), policy, std::move(wakeup)))
{
}
GASpatialPreviewSession::~GASpatialPreviewSession() = default;
bool GASpatialPreviewSession::load(std::shared_ptr<const GADataObject> data)
{
    return submit(std::move(data), true);
}
bool GASpatialPreviewSession::subtract(std::shared_ptr<const GADataObject> data)
{
    return submit(std::move(data), false);
}
bool GASpatialPreviewSession::submit(std::shared_ptr<const GADataObject> data, bool replace)
{
    impl_->check();
    if (!data || pending() || (!replace && impl_->scene->ids().empty()))
        return false;
    auto job = std::make_shared<ImportJob>();
    job->replace = replace;
    ga::session::Operation operation;
    operation.compute = [job, data = std::move(data), backend = impl_->backend]
    {
        job->result = backend->importGeometry(*data);
        if (job->result.status != GAGeometryStatus::Success || !job->result.geometry)
            throw std::runtime_error(job->result.message.empty() ? "Solid import failed" : job->result.message);
    };
    operation.complete = [this, job](const ga::session::StepCompletion& result)
    {
        if (result.status == ga::session::StepStatus::Published)
            impl_->imported = job;
        else if (result.status == ga::session::StepStatus::Failed)
        {
            try
            {
                if (result.error)
                    std::rethrow_exception(result.error);
                throw std::runtime_error("Solid import failed");
            }
            catch (const std::exception& e)
            {
                impl_->error = e.what();
            }
            catch (...)
            {
                impl_->error = "Unknown solid import failure";
            }
        }
    };
    if (!impl_->imports.submit(std::move(operation)))
        return false;
    impl_->error.clear();
    return true;
}
bool GASpatialPreviewSession::subdivide(unsigned depth)
{
    impl_->check();
    if (pending() || impl_->scene->ids().empty())
        return false;
    try
    {
        impl_->scene->setSubdivisionCompletion(
            [this](const auto& result)
            {
                if (result.status == GASpatialStepStatus::Failed)
                    impl_->error = result.message;
            });
        impl_->scene->requestPrepartition(depth);
        impl_->error.clear();
        // Wake the owner so the first maintenance job can start.
        impl_->notify();
        return true;
    }
    catch (const std::exception& e)
    {
        impl_->error = e.what();
        return false;
    }
}
bool GASpatialPreviewSession::poll()
{
    impl_->check();
    impl_->imports.poll();
    if (impl_->imported)
    {
        const auto imported = std::exchange(impl_->imported, {});
        try
        {
            if (imported->replace)
            {
                auto scene = impl_->makeScene();
                scene->insert(imported->result.geometry);
                auto display = std::make_unique<GASpatialDisplayScheduler>(*scene, impl_->wakeup);
                impl_->replacementDisplay = std::move(display);
                impl_->replacementScene = std::move(scene);
                impl_->replacementDisplay->request();
            }
            else if (!impl_->scene->submitDifference(imported->result.geometry,
                                                     [this](const auto& result)
                                                     {
                                                         if (result.status == GASpatialStepStatus::Failed)
                                                             impl_->error = result.message;
                                                     }))
                throw std::runtime_error("Spatial difference submission failed");
        }
        catch (const std::exception& e)
        {
            impl_->error = e.what();
        }
    }
    bool replaced = false;
    if (impl_->replacementDisplay)
    {
        if (impl_->replacementDisplay->poll())
        {
            // Publish the replacement only after its first frame is ready.
            impl_->display = std::move(impl_->replacementDisplay);
            impl_->scene = std::move(impl_->replacementScene);
            replaced = true;
        }
        else if (!impl_->replacementDisplay->pending())
        {
            impl_->error = impl_->replacementDisplay->error();
            impl_->replacementDisplay.reset();
            impl_->replacementScene.reset();
        }
    }
    const auto revision = impl_->scene->revision();
    impl_->scene->poll();
    if (impl_->scene->revision() != revision)
        impl_->display->request();
    const bool changed = impl_->display->poll() || replaced;
    if (changed)
        impl_->publishedBounds = sceneBounds(*impl_->scene);
    return changed;
}
void GASpatialPreviewSession::wait()
{
    impl_->check();
    impl_->imports.wait();
    impl_->scene->wait();
    impl_->display->wait();
    if (impl_->replacementDisplay)
        impl_->replacementDisplay->wait();
}
void GASpatialPreviewSession::cancel()
{
    impl_->check();
    impl_->imports.cancel();
    impl_->imported.reset();
    impl_->scene->cancel();
    if (impl_->replacementDisplay)
        impl_->replacementDisplay->clear();
    impl_->notify();
}
bool GASpatialPreviewSession::pending() const
{
    impl_->check();
    return impl_->imports.pending() || bool(impl_->imported) || bool(impl_->replacementDisplay) ||
           impl_->scene->pending() || impl_->display->pending();
}
ga::render::MeshFrame GASpatialPreviewSession::frame() const
{
    impl_->check();
    return impl_->display->frame();
}
std::optional<ga::spatial_scene::Bounds> GASpatialPreviewSession::bounds() const
{
    impl_->check();
    return impl_->publishedBounds;
}
GASpatialDisplayStatistics GASpatialPreviewSession::displayStatistics() const
{
    impl_->check();
    return impl_->display->statistics();
}
std::string GASpatialPreviewSession::error() const
{
    impl_->check();
    return impl_->error.empty() ? impl_->display->error() : impl_->error;
}
