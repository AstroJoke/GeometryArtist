#include "GAHelicalMeshSession.h"

#include <cmath>
#include <limits>
#include <stdexcept>
#include <thread>

namespace
{
constexpr std::size_t Coordinates = 3;
constexpr std::size_t TriangleCorners = 3;
struct Job
{
    std::unique_ptr<GAMeshDataObject> mesh;
    GAHelicalMeshReport report;
};
void checkStop(std::stop_token token)
{
    if (token.stop_requested())
        throw std::runtime_error("Helical mesh generation cancelled");
}
double milliseconds(ga::session::StepClock::time_point start)
{
    return std::chrono::duration<double, std::milli>(ga::session::StepClock::now() - start).count();
}
void generate(const GAHelicalMeshRequest& request, const IGASpatialGeometryBackend& backend, Job& job,
              std::stop_token token)
{
    checkStop(token);
    if (!std::isfinite(request.axialOffset))
        throw std::invalid_argument("Axial offset must be finite");
    const auto began = ga::session::StepClock::now();
    const auto generated = ga::parametric::generateHelicalMesh(request.profile, request.parameters);
    checkStop(token);
    if (generated.vertices.size() > (std::numeric_limits<std::uint32_t>::max)() ||
        generated.vertices.size() > (std::numeric_limits<std::size_t>::max)() / Coordinates ||
        generated.triangles.size() > (std::numeric_limits<std::size_t>::max)() / TriangleCorners)
        throw std::length_error("Helical mesh exceeds neutral buffer limits");
    std::vector<double> points;
    std::vector<std::uint32_t> indices;
    points.reserve(generated.vertices.size() * Coordinates);
    indices.reserve(generated.triangles.size() * TriangleCorners);
    for (auto point : generated.vertices)
    {
        checkStop(token);
        // New generated double coordinates, not a transform of persistent exact state.
        point[1] += request.axialOffset;
        for (auto value : point)
        {
            if (!std::isfinite(value))
                throw std::invalid_argument("Generated coordinate overflow");
            points.push_back(value);
        }
    }
    for (const auto& triangle : generated.triangles)
    {
        checkStop(token);
        for (auto index : triangle)
        {
            if (index >= generated.vertices.size())
                throw std::runtime_error("Invalid generated index");
            indices.push_back(static_cast<std::uint32_t>(index));
        }
    }
    auto mesh = std::make_unique<GAMeshDataObject>("Helical mesh");
    if (!mesh->setData({points.data(), generated.vertices.size(), indices.data(), indices.size()}))
        throw std::runtime_error("Cannot create helical mesh data");
    job.report = {generated.vertices.size(),     generated.triangles.size(), generated.segmentCount,
                  generated.railChordErrorBound, milliseconds(began),        0};
    checkStop(token);
    const auto validating = ga::session::StepClock::now();
    const auto native = backend.importGeometry(*mesh);
    job.report.validationMs = milliseconds(validating);
    checkStop(token);
    if (native.status != GAGeometryStatus::Success || !native.geometry || !native.geometry->bounds())
        throw std::runtime_error(native.message.empty() ? "Generated mesh is not a valid solid" : native.message);
    job.mesh = std::move(mesh);
}
} // namespace
class GAHelicalMeshSession::Impl
{
public:
    Impl(std::shared_ptr<const IGASpatialGeometryBackend> backend, ga::session::Wakeup wakeup)
        : backend(std::move(backend))
        , session({}, std::move(wakeup))
    {
        if (!this->backend)
            throw std::invalid_argument("Missing helical validation backend");
    }
    void check() const
    {
        if (std::this_thread::get_id() != owner)
            throw std::logic_error("Helical session belongs to its owner thread");
    }
    std::shared_ptr<const IGASpatialGeometryBackend> backend;
    const std::thread::id owner = std::this_thread::get_id();
    std::unique_ptr<GAMeshDataObject> mesh;
    GAHelicalMeshReport report;
    std::string error;
    std::stop_source cancellation;
    ga::session::TaskQueue session; // Join first; worker captures no live UI/store.
};
GAHelicalMeshSession::GAHelicalMeshSession(std::shared_ptr<const IGASpatialGeometryBackend> backend,
                                           ga::session::Wakeup wakeup)
    : impl_(std::make_unique<Impl>(std::move(backend), std::move(wakeup)))
{
}
GAHelicalMeshSession::~GAHelicalMeshSession()
{
    impl_->cancellation.request_stop();
}
bool GAHelicalMeshSession::start(GAHelicalMeshRequest request)
{
    impl_->check();
    if (pending())
        return false;
    auto job = std::make_shared<Job>();
    std::stop_source cancellation;
    ga::session::Operation operation;
    operation.compute = [job, request = std::move(request), backend = impl_->backend, token = cancellation.get_token()]
    {
        generate(request, *backend, *job, token);
    };
    operation.complete = [this, job](const ga::session::StepCompletion& completion)
    {
        if (completion.status == ga::session::StepStatus::Cancelled)
            return;
        if (completion.error)
        {
            try
            {
                std::rethrow_exception(completion.error);
            }
            catch (const std::exception& e)
            {
                impl_->error = e.what();
            }
            catch (...)
            {
                impl_->error = "Unknown helical mesh failure";
            }
            return;
        }
        impl_->mesh = std::move(job->mesh);
        impl_->report = job->report;
    };
    if (!impl_->session.submit(std::move(operation)))
        return false;
    impl_->cancellation = std::move(cancellation);
    impl_->mesh.reset();
    impl_->report = {};
    impl_->error.clear();
    return true;
}
bool GAHelicalMeshSession::poll()
{
    impl_->check();
    return impl_->session.poll();
}
void GAHelicalMeshSession::wait()
{
    impl_->check();
    impl_->session.wait();
}
void GAHelicalMeshSession::cancel()
{
    impl_->check();
    impl_->cancellation.request_stop();
    impl_->session.cancel();
    impl_->mesh.reset();
}
bool GAHelicalMeshSession::pending() const
{
    impl_->check();
    return impl_->session.pending();
}
std::unique_ptr<GAMeshDataObject> GAHelicalMeshSession::takeMesh()
{
    impl_->check();
    return std::move(impl_->mesh);
}
const GAHelicalMeshReport& GAHelicalMeshSession::report() const
{
    impl_->check();
    return impl_->report;
}
const std::string& GAHelicalMeshSession::error() const
{
    impl_->check();
    return impl_->error;
}
