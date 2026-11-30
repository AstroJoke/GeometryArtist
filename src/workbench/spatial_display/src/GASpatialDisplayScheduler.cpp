#include "GASpatialDisplayScheduler.h"

#include "GASpatialBooleanSession.h"

#include <exception>
#include <stdexcept>
#include <thread>
#include <utility>

namespace
{
constexpr std::size_t DisplayQueueLimit = 1;
struct DisplayJob
{
    GASpatialDisplayRequest request;
    GASpatialDisplayResult result;
};
} // namespace
class GASpatialDisplayScheduler::Impl
{
public:
    Impl(const GASpatialBooleanSession& s, ga::session::Wakeup w)
        : scene(s)
        , wakeup(std::move(w))
        , bridge(s)
        , jobs({DisplayQueueLimit}, wakeup)
    {
    }
    const GASpatialBooleanSession& scene;
    ga::session::Wakeup wakeup;
    const std::thread::id owner = std::this_thread::get_id();
    GASpatialDisplayBridge bridge;
    bool dirty = false;
    std::string error;
    std::shared_ptr<DisplayJob> completed;
    ga::session::TaskQueue jobs; // Last: join before callback-owned state is destroyed.
    void check() const
    {
        if (owner != std::this_thread::get_id())
            throw std::logic_error("Display scheduler owner thread required");
    }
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
};
GASpatialDisplayScheduler::GASpatialDisplayScheduler(const GASpatialBooleanSession& s, ga::session::Wakeup w)
    : impl_(std::make_unique<Impl>(s, std::move(w)))
{
}
GASpatialDisplayScheduler::~GASpatialDisplayScheduler() = default;
void GASpatialDisplayScheduler::request()
{
    impl_->check();
    impl_->dirty = true;
    impl_->notify();
}
bool GASpatialDisplayScheduler::poll()
{
    impl_->check();
    impl_->jobs.poll();
    bool published = false;
    if (impl_->completed)
    {
        published = impl_->bridge.publish(impl_->completed->result);
        impl_->completed.reset();
        if (!published)
            impl_->dirty = true;
        else
            impl_->error.clear();
    }
    if (!impl_->jobs.pending() && impl_->dirty)
    {
        impl_->dirty = false;
        // Same-revision dirty notifications need no export. Failures retry only on an explicit request.
        if (impl_->bridge.revision() == impl_->scene.revision())
            return published;
        try
        {
            auto job = std::make_shared<DisplayJob>();
            job->request = impl_->bridge.capture();
            ga::session::Operation operation;
            operation.compute = [job]
            {
                job->result = GASpatialDisplayBridge::prepare(job->request);
            };
            operation.complete = [this, job](const ga::session::StepCompletion& result)
            {
                if (result.status == ga::session::StepStatus::Published)
                    impl_->completed = job;
                else if (result.status == ga::session::StepStatus::Failed)
                {
                    try
                    {
                        if (result.error)
                            std::rethrow_exception(result.error);
                        throw std::runtime_error("Display preparation failed");
                    }
                    catch (const std::exception& e)
                    {
                        impl_->error = e.what();
                    }
                    catch (...)
                    {
                        impl_->error = "Unknown display preparation failure";
                    }
                }
            };
            if (!impl_->jobs.submit(std::move(operation)))
                throw std::runtime_error("Display queue rejected a request");
        }
        catch (const std::exception& e)
        {
            impl_->error = e.what();
        }
    }
    return published;
}
void GASpatialDisplayScheduler::wait()
{
    impl_->check();
    impl_->jobs.wait();
}
void GASpatialDisplayScheduler::clear()
{
    impl_->check();
    impl_->jobs.cancel();
    impl_->dirty = false;
    impl_->completed.reset();
    impl_->bridge.clear();
    impl_->error.clear();
}
bool GASpatialDisplayScheduler::pending() const
{
    impl_->check();
    return impl_->dirty || impl_->jobs.pending() || bool(impl_->completed);
}
ga::render::MeshFrame GASpatialDisplayScheduler::frame() const
{
    impl_->check();
    return impl_->bridge.frame();
}
GASpatialDisplayStatistics GASpatialDisplayScheduler::statistics() const
{
    impl_->check();
    return impl_->bridge.statistics();
}
std::string GASpatialDisplayScheduler::error() const
{
    impl_->check();
    return impl_->error;
}

std::optional<std::uint64_t> GASpatialDisplayScheduler::revision() const
{
    impl_->check();
    return impl_->bridge.revision();
}
