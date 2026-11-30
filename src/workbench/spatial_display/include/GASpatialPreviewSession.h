#pragma once

#include "GASpatialBooleanSession.h"
#include "GASpatialDisplayBridge.h"

// The owner submits immutable inputs and polls for published frames. Busy sessions reject new commands.
class GASpatialPreviewSession
{
public:
    GASpatialPreviewSession(std::shared_ptr<const IGASpatialGeometryBackend> backend,
                            GASpatialSessionPolicy policy = {}, ga::session::Wakeup wakeup = {});
    ~GASpatialPreviewSession();
    GASpatialPreviewSession(const GASpatialPreviewSession&) = delete;
    GASpatialPreviewSession& operator=(const GASpatialPreviewSession&) = delete;
    bool load(std::shared_ptr<const GADataObject> data);
    bool subtract(std::shared_ptr<const GADataObject> data);
    bool subdivide(unsigned depth = 1);
    bool poll();   // True when a new frame is available.
    void wait();   // For headless consumers draining background work.
    void cancel(); // Keep published work and discard unfinished operations.
    bool pending() const;
    ga::render::MeshFrame frame() const;
    std::optional<ga::spatial_scene::Bounds> bounds() const;
    GASpatialDisplayStatistics displayStatistics() const;
    std::string error() const;

private:
    bool submit(std::shared_ptr<const GADataObject> data, bool replace);
    class Impl;
    std::unique_ptr<Impl> impl_;
};
