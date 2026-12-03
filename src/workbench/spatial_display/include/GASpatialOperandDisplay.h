#pragma once
#include "GAMeshFrame.h"

#include <optional>

inline constexpr ga::render::Color4f GASpatialDefaultOperandColor{1.0f, 0.55f, 0.1f, 1.0f};

struct GASpatialPreviewDisplayPolicy
{
    // Opt-in: CPU-only consumers need not prepare an operand display.
    bool prepareOperand = false;
    bool prepareWorkflowViews = false;
};
// Display-only source geometry and endpoint model, synchronized with the published stock frame.
struct GASpatialOperandDisplay
{
    std::shared_ptr<const ga::render::MeshGeometry> geometry;
    ga::render::Matrix4f model;
    std::uint64_t sceneRevision = 0;
    std::optional<std::size_t> sample;
};

// Append a wireframe overlay with a frame-local, collision-free ID; never a domain object ID.
void gaAppendSpatialOperand(ga::render::MeshFrame& frame, const GASpatialOperandDisplay& operand);
