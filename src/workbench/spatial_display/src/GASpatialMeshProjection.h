#pragma once
#include "GACoordinateFrames.h"
#include "GAMeshFrame.h"
#include "IGASpatialMotionBackend.h"
// World placement of the original cutter after a validated motion, before the stock-local transform.
ga::coordinates::FrameTransformSnapshot gaSpatialOperandEndPlacement(GASpatialMotionRequest request);

// Private display projection; never changes exact geometry.
std::shared_ptr<const ga::render::MeshGeometry> gaProjectSpatialMesh(const GASpatialGeometry& geometry);
ga::render::Matrix4f gaSpatialOperandModel(const ga::coordinates::FrameTransformSnapshot& placement,
                                           ga::coordinates::Vector3 sceneDisplacement = {});

struct GASpatialWorkflowView;
class GASpatialPoseSequence;
enum class GASpatialPoseSequenceMode;
GASpatialWorkflowView gaProjectToolpath(const GASpatialPoseSequence& sequence, GASpatialPoseSequenceMode mode);
