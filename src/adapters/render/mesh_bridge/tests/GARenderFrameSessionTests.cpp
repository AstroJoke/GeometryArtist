#include "GARenderFrameSession.h"

#include <functional>
#include <iostream>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
void check(bool ok, const char* message)
{
    if (!ok)
        throw std::runtime_error(message);
}
class RecordingAssembly final : public GARenderAssembly
{
public:
    std::string failure;
    bool offscreen = false;
    bool throws = false, initialized = false, attached = false, frame = false, invalidDetach = false;
    int begins = 0, ends = 0, draws = 0, uploads = 0;
    GARenderHandle next = 10;
    std::map<GARenderHandle, bool> meshes;
    std::vector<std::string> events;
    GARenderFrameInfo lastCamera;
    std::uint64_t lastTimeout = 0;
    GARenderObserver observer = nullptr;
    void* observerData = nullptr;
    GARenderResult operation(const char* name)
    {
        events.emplace_back(name);
        if (failure == name)
        {
            if (throws)
                throw std::runtime_error(name);
            return GARenderResult::BackendError;
        }
        return GARenderResult::Success;
    }
    bool init() override
    {
        if (failure == "allocation")
            throw std::bad_alloc();
        initialized = operation("init") == GARenderResult::Success;
        return initialized;
    }
    void shutdown() noexcept override
    {
        events.emplace_back("shutdown");
        initialized = attached = frame = false;
        meshes.clear();
    }
    bool isInitialized() const noexcept override
    {
        return initialized;
    }
    const char* rendererName() const noexcept override
    {
        return "recording";
    }
    std::uint32_t rendererVersion() const noexcept override
    {
        return 1;
    }
    GARenderBackend backend() const noexcept override
    {
        return GARenderBackend::Metal;
    }
    GARenderCapability capabilities() const noexcept override
    {
        return offscreen ? GARenderCapability::TriangleMesh | GARenderCapability::Offscreen
                         : GARenderCapability::TriangleMesh;
    }
    bool isBackendAvailable() const noexcept override
    {
        return true;
    }
    bool setProperty(const char*, const char*) override
    {
        return false;
    }
    const char* property(const char*) const noexcept override
    {
        return nullptr;
    }
    GARenderResult attachSurface(const GANativeRenderSurface&) override
    {
        auto r = operation("attach");
        attached = r == GARenderResult::Success;
        return r;
    }
    void detachSurface() noexcept override
    {
        invalidDetach = invalidDetach || !initialized;
        events.emplace_back("detach");
        attached = frame = false;
    }
    bool hasSurface() const noexcept override
    {
        return attached;
    }
    GARenderResult resizeSurface(std::uint32_t, std::uint32_t, float) override
    {
        return operation("resize");
    }
    GARenderHandle createMesh(const GAMeshBufferView&) override
    {
        ++uploads;
        if (operation("upload") != GARenderResult::Success)
            return 0;
        auto h = next++;
        meshes[h] = true;
        return h;
    }
    GARenderResult updateMesh(GARenderHandle, const GAMeshBufferView&) override
    {
        return GARenderResult::Unsupported;
    }
    void destroyMesh(GARenderHandle h) noexcept override
    {
        events.emplace_back("destroy");
        meshes.erase(h);
    }
    bool isMeshValid(GARenderHandle h) const noexcept override
    {
        return meshes.contains(h);
    }
    void releaseUnusedResources() override
    {
        throw std::runtime_error("Unexpected global cleanup");
    }
    GARenderResult beginFrame(const GARenderFrameInfo& camera) override
    {
        ++begins;
        check(initialized && attached && !frame, "Invalid backend frame state");
        lastCamera = camera;
        auto r = operation("begin");
        frame = r == GARenderResult::Success;
        return r;
    }
    GARenderResult draw(const GARenderItem* items, std::size_t count) override
    {
        ++draws;
        check(frame, "Draw outside frame");
        for (std::size_t i = 0; i < count; ++i)
            check(isMeshValid(items[i].mesh), "Invalid draw resource");
        return operation("draw");
    }
    GARenderResult endFrame() override
    {
        ++ends;
        check(frame, "Unpaired end");
        frame = false;
        auto result = operation("end");
        if (observer)
            observer({GARenderEventType::FrameCompleted, result, "recorded"}, observerData);
        return result;
    }
    GARenderResult waitIdle(std::uint64_t timeout) override
    {
        lastTimeout = timeout;
        if (failure == "device")
            return GARenderResult::DeviceLost;
        if (failure == "unsupported")
            return GARenderResult::Unsupported;
        return operation("wait");
    }
    void setObserver(GARenderObserver value, void* data) noexcept override
    {
        observer = value;
        observerData = data;
    }
    void clearObserver() noexcept override
    {
        observer = nullptr;
        observerData = nullptr;
    }
};
ga::render::MeshFrame snapshot()
{
    auto g = std::make_shared<ga::render::MeshGeometry>();
    g->triangles = {{{0, 0, 0}, {0, 0, 1}}, {{1, 0, 0}, {0, 0, 1}}, {{0, 1, 0}, {0, 0, 1}}};
    ga::render::MeshFrame frame;
    frame.meshes = {{1, g}};
    return frame;
}
} // namespace
int main()
{
    try
    {
        int nativeToken = 0;
        GANativeRenderSurface surface{&nativeToken, nullptr, nullptr, 64, 64, 1};
        GARenderFrameInfo camera;
        camera.width = camera.height = 64;
        camera.view.values[12] = 3;
        camera.projection.values[0] = 2;
        camera.clearColor[0] = .25f;
        const auto frame = snapshot();
        RecordingAssembly backend;
        {
            GARenderFrameSession session(backend);
            check(session.present(frame, camera) == GARenderResult::InvalidState &&
                      session.waitIdle(1) == GARenderResult::InvalidState &&
                      session.resize(1, 1, 1) == GARenderResult::InvalidState,
                  "Closed commands accepted");
            auto badSurface = surface;
            badSurface.devicePixelRatio = std::numeric_limits<float>::infinity();
            check(session.start(badSurface) == GARenderResult::InvalidArgument && backend.events.empty(),
                  "Invalid surface mutated backend");
            backend.initialized = true;
            check(session.start(surface) == GARenderResult::InvalidState && backend.events.empty(),
                  "Borrowed initialized backend hijacked");
            backend.initialized = false;
            for (auto phase : {"init", "attach", "allocation"})
            {
                backend.failure = phase;
                check(session.start(surface) != GARenderResult::Success && !session.isStarted() &&
                          !backend.initialized && !backend.attached && !backend.invalidDetach,
                      "Failed start not cleaned");
            }
            backend.failure.clear();
            check(session.start(surface) == GARenderResult::Success && session.isStarted(), "Start failed");
            check(session.start(surface) == GARenderResult::InvalidState, "Double start accepted");
            check(session.present(frame, camera) == GARenderResult::Success && backend.begins == 1 &&
                      backend.ends == 1 && backend.lastCamera.view.values[12] == 3 &&
                      backend.lastCamera.projection.values[0] == 2 && backend.lastCamera.clearColor[0] == .25f,
                  "Frame/camera not forwarded");
            check(session.present(frame, camera) == GARenderResult::Success && backend.uploads == 1,
                  "Repeated frame reuploaded");
            auto badCamera = camera;
            badCamera.clearColor[0] = std::numeric_limits<float>::quiet_NaN();
            check(session.present(frame, badCamera) == GARenderResult::InvalidArgument && session.isStarted(),
                  "Invalid camera closed session");
            auto unsupported = frame;
            unsupported.meshes[0].normalColors = true;
            const int before = backend.begins;
            check(session.present(unsupported, camera) == GARenderResult::Unsupported && backend.begins == before &&
                      session.isStarted(),
                  "Unsupported style opened frame");
            const auto beforeLightUploads = backend.uploads;
            check(session.present(frame, camera, GARenderShading::DirectionalLambert) == GARenderResult::Unsupported &&
                      backend.uploads == beforeLightUploads && backend.begins == before && session.isStarted(),
                  "Unsupported light mode allocated/opened frame");
            auto badLight = camera;
            badLight.light.diffuse = 1;
            for (auto& value : badLight.light.direction)
                value = 0;
            check(session.present(frame, badLight) == GARenderResult::InvalidArgument && session.isStarted() &&
                      backend.uploads == beforeLightUploads,
                  "Invalid light changed session/resources");
            backend.failure = "upload";
            check(session.present(snapshot(), camera) == GARenderResult::BackendError && session.isStarted() &&
                      backend.meshes.size() == 1,
                  "Upload failure lost previous resources");
            backend.failure.clear();
            struct Callback
            {
                GARenderFrameSession& session;
                bool rejected = false;
            } callback{session};
            backend.setObserver(
                [](const GARenderEvent&, void* data) noexcept
                {
                    auto& c = *static_cast<Callback*>(data);
                    c.rejected = c.session.stop() == GARenderResult::InvalidState;
                },
                &callback);
            check(session.present(frame, camera) == GARenderResult::Success && callback.rejected,
                  "Reentrant stop not rejected");
            check(backend.observerData == &callback, "Observer ownership changed");
            backend.clearObserver();
            const auto drawCount = backend.draws;
            check(session.present({}, camera) == GARenderResult::Success && backend.draws == drawCount &&
                      backend.meshes.empty(),
                  "Empty frame did not clear resources/pair frame");
            check(session.resize(0, 1, 1) == GARenderResult::InvalidArgument && session.isStarted(),
                  "Bad resize changed session");
            check(session.resize(128, 128, 2) == GARenderResult::Success, "Resize forwarding");
            backend.failure = "unsupported";
            check(session.waitIdle(987) == GARenderResult::Unsupported && backend.lastTimeout == 987 &&
                      session.isStarted(),
                  "Unsupported wait forged success/reset");
            backend.failure = "device";
            check(session.waitIdle(0) == GARenderResult::DeviceLost && !session.isStarted(), "Device loss not closed");
            for (auto phase : {"begin", "draw", "end", "resize", "wait"})
                for (bool throwing : {false, true})
                {
                    backend.failure.clear();
                    backend.throws = false;
                    check(session.start(surface) == GARenderResult::Success, "Explicit restart failed");
                    backend.failure = phase;
                    backend.throws = throwing;
                    const auto ends = backend.ends;
                    GARenderResult result;
                    if (backend.failure == "resize")
                        result = session.resize(128, 128, 1);
                    else if (backend.failure == "wait")
                        result = session.waitIdle(10);
                    else
                        result = session.present(frame, camera);
                    check(result == GARenderResult::BackendError, "Failure not propagated");
                    if (backend.failure == "wait" && !throwing)
                        check(session.isStarted(), "Wait failure implicitly reset");
                    else
                        check(!session.isStarted() && !backend.initialized && backend.meshes.empty(),
                              "Failure did not close session");
                    if (backend.failure == "draw" || backend.failure == "end")
                        check(backend.ends == ends + 1, "Frame not ended exactly once");
                    if (backend.failure == "begin")
                        check(backend.ends == ends, "End without successful begin");
                    check(session.stop() == GARenderResult::Success && session.stop() == GARenderResult::Success,
                          "Stop not idempotent");
                }
            backend.failure.clear();
            backend.throws = false;
            check(session.start(surface) == GARenderResult::Success &&
                      session.present(frame, camera) == GARenderResult::Success,
                  "Final restart failed");
            backend.events.clear();
        }
        check(backend.events == std::vector<std::string>({"destroy", "detach", "shutdown"}) && backend.meshes.empty(),
              "Shutdown order/lifetime incorrect");
        {
            RecordingAssembly recorder;
            GARenderFrameSession offscreenSession(recorder);
            GANativeRenderSurface target;
            target.width = target.height = 64;
            check(offscreenSession.start(target) == GARenderResult::InvalidArgument && recorder.events.empty(),
                  "Null surface accepted without offscreen capability");
            recorder.offscreen = true;
            check(offscreenSession.start(target) == GARenderResult::Success && recorder.attached,
                  "Offscreen opt-in did not allow a null native surface");
            check(offscreenSession.stop() == GARenderResult::Success, "Offscreen teardown");
        }
        std::cout << "GA frame session: lifecycle, camera, resource reuse, failure cleanup, reentrancy and explicit "
                     "restart passed\n";
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
