#pragma once
#include "GASpatialPreviewSession.h"

enum class GASpatialJogMode
{
    ConvexSweep,
    EndpointCut
};

// The preview must outlive this owner-thread controller. Each published cut advances the committed pose.
class GASpatialJogSession
{
public:
    explicit GASpatialJogSession(GASpatialPreviewSession& preview);
    GASpatialJogSession(const GASpatialJogSession&) = delete;
    GASpatialJogSession& operator=(const GASpatialJogSession&) = delete;
    bool bind(std::shared_ptr<const GADataObject> operand, GASpatialJogMode mode = GASpatialJogMode::ConvexSweep);
    bool translate(ga::coordinates::Vector3 sceneOffset);
    void poll(); // After preview.poll(), never wait on the GUI.
    bool available() const noexcept;
    bool pending() const noexcept;
    ga::coordinates::RigidPose pose() const noexcept;
    const std::string& error() const noexcept;

private:
    GASpatialPreviewSession& preview_;
    std::shared_ptr<const GADataObject> operand_;
    // Reuse the native cutter after the first published step.
    GASpatialGeometry nativeOperand_;
    GASpatialJogMode mode_ = GASpatialJogMode::ConvexSweep;
    ga::coordinates::RigidPose committed_;
    std::optional<ga::coordinates::RigidPose> proposed_;
    std::uint64_t revision_ = 0;
    std::string error_;
};
