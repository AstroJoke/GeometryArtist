#include "GAMeshFrame.h"

#include <iostream>
#include <utility>

// Link only the contract target to verify submission from a Qt-free host.
class RecordingConsumer : public ga::render::MeshFrameConsumer
{
public:
    ga::render::MeshFrame lastFrame;
    void setFrame(ga::render::MeshFrame frame) override
    {
        ga::render::validateMeshFrame(frame);
        lastFrame = std::move(frame);
    }
};

int main()
{
    using namespace ga::render;
    auto geometry = std::make_shared<MeshGeometry>();
    geometry->triangles = {{{0, 0, 0}, {0, 0, 1}}, {{1, 0, 0}, {0, 0, 1}}, {{0, 1, 0}, {0, 0, 1}}};
    MeshFrame frame;
    frame.meshes.push_back({1, geometry});
    if (frame.meshes.front().batchGroup != 0)
        return 5;
    frame.meshes.front().batchGroup = 37;
    RecordingConsumer recorder;
    MeshFrameConsumer& consumer = recorder;
    consumer.setFrame(frame);
    if (recorder.lastFrame.meshes.front().geometry != geometry)
        return 1;
    if (recorder.lastFrame.meshes.front().batchGroup != 37)
        return 6;
    frame.meshes.front().id = 0;
    try
    {
        consumer.setFrame(frame);
        return 2;
    }
    catch (const std::invalid_argument&)
    {
    }
    if (recorder.lastFrame.meshes.front().id != 1)
        return 3;
    consumer.setFrame({});
    if (!recorder.lastFrame.meshes.empty())
        return 4;
    std::cout << "Qt-free frame submission passed\n";
}
