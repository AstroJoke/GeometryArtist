#pragma once
#include "GATaskQueue.h"
#include "GASpatialDisplayBridge.h"

#include <string>

// The scene outlives the scheduler. The owner polls and publishes. One worker prepares a captured frame at a time.
class GASpatialDisplayScheduler
{
public:
    GASpatialDisplayScheduler(const GASpatialBooleanSession& scene, ga::session::Wakeup wakeup = {});
    ~GASpatialDisplayScheduler();
    GASpatialDisplayScheduler(const GASpatialDisplayScheduler&) = delete;
    GASpatialDisplayScheduler& operator=(const GASpatialDisplayScheduler&) = delete;
    void request();
    bool poll(); // True only when a new display frame was published.
    void wait(); // Headless drain only.
    void clear();
    bool pending() const;
    ga::render::MeshFrame frame() const;
    std::optional<std::uint64_t> revision() const;
    GASpatialDisplayStatistics statistics() const;
    std::string error() const;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};
