#include "GAMeshRepairSession.h"

#include <stdexcept>
#include <thread>
class GAMeshRepairSession::Impl
{
public:
    Impl(std::shared_ptr<const IGAMeshInputRepairer> backend, ga::session::Wakeup wakeup)
        : backend(std::move(backend))
        , session({}, std::move(wakeup))
    {
        if (!this->backend)
            throw std::invalid_argument("Missing mesh repair backend");
    }
    void check() const
    {
        if (owner != std::this_thread::get_id())
            throw std::logic_error("Repair session belongs to its owner");
    }
    std::shared_ptr<const IGAMeshInputRepairer> backend;
    const std::thread::id owner = std::this_thread::get_id();
    GAMeshInputRepairResult result;
    ga::session::TaskQueue session; // Destroy/join before result/backend.
};
GAMeshRepairSession::GAMeshRepairSession(std::shared_ptr<const IGAMeshInputRepairer> backend,
                                         ga::session::Wakeup wakeup)
    : impl_(std::make_unique<Impl>(std::move(backend), std::move(wakeup)))
{
}
GAMeshRepairSession::~GAMeshRepairSession() = default;
bool GAMeshRepairSession::start(std::shared_ptr<const GADataObject> input, GAMeshInputRepairOptions options)
{
    impl_->check();
    if (!input || pending())
        return false;
    auto output = std::make_shared<GAMeshInputRepairResult>();
    ga::session::Operation operation;
    operation.compute = [output, input = std::move(input), options, backend = impl_->backend]
    {
        *output = backend->repair(*input, options);
    };
    operation.complete = [this, output](const ga::session::StepCompletion& completion)
    {
        if (completion.status == ga::session::StepStatus::Cancelled)
            return;
        if (completion.error)
        {
            impl_->result.status = GAGeometryStatus::Failed;
            try
            {
                std::rethrow_exception(completion.error);
            }
            catch (const std::exception& e)
            {
                impl_->result.message = e.what();
            }
            catch (...)
            {
                impl_->result.message = "Unknown repair failure";
            }
            return;
        }
        impl_->result = std::move(*output);
        if (impl_->result.status != GAGeometryStatus::Success)
            impl_->result.mesh.reset();
        else if (!impl_->result.mesh)
        {
            impl_->result.status = GAGeometryStatus::Failed;
            impl_->result.message = "Repair backend returned no mesh";
        }
    };
    if (!impl_->session.submit(std::move(operation)))
        return false;
    impl_->result = {};
    return true;
}
bool GAMeshRepairSession::poll()
{
    impl_->check();
    return impl_->session.poll();
}
void GAMeshRepairSession::wait()
{
    impl_->check();
    impl_->session.wait();
}
void GAMeshRepairSession::cancel()
{
    impl_->check();
    if (!pending())
        return;
    impl_->session.cancel();
    impl_->result = {};
    impl_->result.status = GAGeometryStatus::Cancelled;
}
bool GAMeshRepairSession::pending() const
{
    impl_->check();
    return impl_->session.pending();
}
std::unique_ptr<GAMeshDataObject> GAMeshRepairSession::takeMesh()
{
    impl_->check();
    return std::move(impl_->result.mesh);
}
const GAMeshInputRepairReport& GAMeshRepairSession::report() const
{
    impl_->check();
    return impl_->result.report;
}
GAGeometryStatus GAMeshRepairSession::status() const
{
    impl_->check();
    return impl_->result.status;
}
const std::string& GAMeshRepairSession::error() const
{
    impl_->check();
    return impl_->result.message;
}
