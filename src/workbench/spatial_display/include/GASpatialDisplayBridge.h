#pragma once

#include "GAMeshFrame.h"

#include <memory>
#include <optional>

class GASpatialBooleanSession;
class GASpatialDisplayBridge;

struct GASpatialDisplayStatistics
{
    std::size_t exported = 0, reused = 0, removed = 0, vertices = 0;
    double preparationMs = 0;
};

// Immutable work owns captured geometry and prior display caches, never the live scene.
class GASpatialDisplayRequest
{
public:
    GASpatialDisplayRequest() = default;

private:
    struct State;
    std::shared_ptr<const State> state_;
    friend class GASpatialDisplayBridge;
};
class GASpatialDisplayResult
{
public:
    GASpatialDisplayResult() = default;

private:
    struct State;
    std::shared_ptr<const State> state_;
    friend class GASpatialDisplayBridge;
    friend class GASpatialDisplayRequest;
};

// Workbench display projection of a borrowed spatial scene.
// Scene outlives the bridge. All calls except prepare belong to its creating thread, after scene.poll returns.
class GASpatialDisplayBridge
{
public:
    explicit GASpatialDisplayBridge(const GASpatialBooleanSession& scene);
    ~GASpatialDisplayBridge();
    GASpatialDisplayBridge(const GASpatialDisplayBridge&) = delete;
    GASpatialDisplayBridge& operator=(const GASpatialDisplayBridge&) = delete;

    GASpatialDisplayRequest capture();
    // Background-safe; failure throws without altering published display. Bridge/scene may be destroyed.
    static GASpatialDisplayResult prepare(const GASpatialDisplayRequest& request);
    // Accept only this bridge's latest request and current scene revision; reject repeats/stale/foreign work.
    bool publish(const GASpatialDisplayResult& result);
    ga::render::MeshFrame frame() const;
    std::optional<std::uint64_t> revision() const;
    GASpatialDisplayStatistics statistics() const;
    void clear();

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};
