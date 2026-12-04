#include "GARenderFramePolicy.h"
#include "GARenderMeshBridge.h"

#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
#include <map>
#include <stdexcept>

namespace
{
void check(bool value, const char* message)
{
    if (!value)
        throw std::runtime_error(message);
}
class Backend final : public GARenderResourcePolicy, public GARenderFramePolicy
{
public:
    struct Mesh
    {
        std::vector<float> xyz;
        GAPrimitiveType primitive;
        std::vector<float> normals;
    };
    std::map<GARenderHandle, Mesh> meshes;
    GARenderHandle next = 100;
    int creates = 0, destroys = 0, failAt = 0;
    bool throwFailure = false, active = false;
    std::vector<GARenderItem> submitted;
    GARenderHandle createMesh(const GAMeshBufferView& view) override
    {
        ++creates;
        if (creates == failAt)
        {
            if (throwFailure)
                throw std::runtime_error("Upload failure");
            return GAInvalidRenderHandle;
        }
        check(view.vertexScalarType == GAVertexScalarType::Float32 && view.indexCount == 0, "Unexpected buffer format");
        Mesh mesh{{}, view.primitiveType};
        for (std::size_t i = 0; i < view.vertexCount; ++i)
        {
            float xyz[3];
            std::memcpy(xyz, static_cast<const char*>(view.vertices) + i * view.vertexStride, sizeof(xyz));
            mesh.xyz.insert(mesh.xyz.end(), xyz, xyz + 3);
            if (view.hasNormals)
            {
                float normal[3];
                check(view.normalOffset <= view.vertexStride && view.vertexStride - view.normalOffset >= sizeof(normal),
                      "Invalid normal layout");
                std::memcpy(normal, static_cast<const char*>(view.vertices) + i * view.vertexStride + view.normalOffset,
                            sizeof(normal));
                mesh.normals.insert(mesh.normals.end(), normal, normal + 3);
            }
        }
        auto handle = next++;
        meshes.emplace(handle, std::move(mesh));
        return handle;
    }
    GARenderResult updateMesh(GARenderHandle, const GAMeshBufferView&) override
    {
        throw std::runtime_error("Live resource was mutated");
    }
    void destroyMesh(GARenderHandle h) noexcept override
    {
        ++destroys;
        meshes.erase(h);
    }
    bool isMeshValid(GARenderHandle h) const noexcept override
    {
        return meshes.contains(h);
    }
    void releaseUnusedResources() override
    {
        throw std::runtime_error("Foreign resources affected");
    }
    GARenderResult beginFrame(const GARenderFrameInfo&) override
    {
        if (active)
            return GARenderResult::InvalidState;
        active = true;
        submitted.clear();
        return GARenderResult::Success;
    }
    GARenderResult draw(const GARenderItem* items, std::size_t count) override
    {
        if (!active)
            return GARenderResult::InvalidState;
        for (std::size_t i = 0; i < count; ++i)
            if (!isMeshValid(items[i].mesh))
                return GARenderResult::InvalidArgument;
        submitted.insert(submitted.end(), items, items + count);
        return GARenderResult::Success;
    }
    GARenderResult endFrame() override
    {
        active = false;
        return GARenderResult::Success;
    }
    GARenderResult waitIdle(std::uint64_t) override
    {
        return GARenderResult::Success;
    }
};
std::shared_ptr<const ga::render::MeshGeometry> triangle(float x = 0)
{
    auto geometry = std::make_shared<ga::render::MeshGeometry>();
    geometry->triangles = {{{x, 0, 0}, {0, 0, 1}}, {{x + 1, 0, 0}, {0, 0, 1}}, {{x, 1, 0}, {0, 0, 1}}};
    return geometry;
}
void toolpathLines()
{
    Backend backend;
    GARenderMeshBridge bridge(backend);
    auto path = std::make_shared<ga::render::MeshGeometry>();
    path->lines = {{{2, 0, 0}, {0, 0, 1}}, {{3, 1, 0}, {0, 0, 1}}};
    ga::render::MeshFrame frame;
    frame.meshes = {{7, path}, {8, triangle()}};
    for (auto& draw : frame.meshes)
        draw.batchGroup = 1;
    ga::render::MeshBatchPolicy batching;
    batching.enabled = true;
    check(bridge.synchronize(frame, GARenderShading::DirectionalLambert, batching) == GARenderResult::Success &&
              bridge.items().size() == 2, "Toolpath lost alongside triangle meshes");
    const auto& line = backend.meshes.at(bridge.items().front().mesh);
    check(line.primitive == GAPrimitiveType::Lines && line.xyz == std::vector<float>({2, 0, 0, 3, 1, 0}) &&
              bridge.items().front().shading == GARenderShading::Unlit, "Toolpath line upload");
}
void batching()
{
    Backend backend;
    GARenderMeshBridge bridge(backend);
    ga::render::MeshBatchPolicy policy{true, 2, 6};
    ga::render::MeshFrame frame;
    frame.meshes = {{10, triangle()}, {11, triangle(2)}, {20, triangle(4)}, {21, triangle(6)}};
    frame.meshes[0].batchGroup = frame.meshes[1].batchGroup = 20;
    frame.meshes[2].batchGroup = frame.meshes[3].batchGroup = 10;
    auto sync = [&](const auto& f)
    {
        return bridge.synchronize(f, GARenderShading::Unlit, policy);
    };
    check(sync(frame) == GARenderResult::Success && bridge.items().size() == 2 && backend.creates == 2,
          "Initial batch");
    auto first = bridge.items()[0].mesh, second = bridge.items()[1].mesh;
    check(bridge.items()[0].objectId == 0 && bridge.items()[1].objectId == 0, "Batch impersonates an object");
    auto members = bridge.batchMembers(first);
    check(members.size() == 2 && members[0] == 10 && members[1] == 11 && bridge.batchMembers(999).empty(),
          "Batch membership");
    check(backend.meshes.at(first).xyz == std::vector<float>({0, 0, 0, 1, 0, 0, 0, 1, 0, 2, 0, 0, 3, 0, 0, 2, 1, 0}),
          "Batch triangle order");
    check(bridge.batchStatistics().sourceDraws == 4 && bridge.batchStatistics().batchPages == 2 &&
              bridge.batchStatistics().rebuiltPages == 2,
          "Batch counters");
    frame.meshes[0].geometry = triangle(.1f);
    check(sync(frame) == GARenderResult::Success && bridge.items()[1].mesh == second &&
              bridge.batchStatistics().rebuiltPages == 1 && backend.creates == 3,
          "Unrelated page uploaded");
    first = bridge.items()[0].mesh;
    for (auto& draw : frame.meshes)
    {
        draw.color = {.2f, .3f, .4f, 1};
        draw.model.elements[12] = 2;
    }
    check(sync(frame) == GARenderResult::Success && bridge.items()[0].mesh == first &&
              bridge.items()[1].mesh == second && bridge.batchStatistics().rebuiltPages == 0,
          "Uniform change rebuilt page");
    auto changed = frame;
    changed.meshes[0].geometry = triangle(.3f);
    changed.meshes[2].geometry = triangle(4.3f);
    for (bool throws : {false, true})
    {
        backend.throwFailure = throws;
        backend.failAt = backend.creates + 2;
        check(sync(changed) == GARenderResult::BackendError && backend.meshes.size() == 2 &&
                  bridge.items()[0].mesh == first && bridge.items()[1].mesh == second &&
                  bridge.batchMembers(first)[1] == 11 && bridge.batchStatistics().rebuiltPages == 0,
              "Batch transaction leak");
    }
    backend.failAt = 0;
    check(sync(changed) == GARenderResult::Success && bridge.batchStatistics().rebuiltPages == 2,
          "Retry reused uncommitted cache");
    frame = changed;
    for (int variant = 0; variant < 4; ++variant)
    {
        auto incompatible = frame;
        if (variant == 0)
            incompatible.meshes[0].color.r = .8f;
        if (variant == 1)
            incompatible.meshes[0].wireframe = true;
        if (variant == 2)
            incompatible.meshes[0].showNormals = true;
        if (variant == 3)
            incompatible.meshes[0].color.a = .5f;
        check(sync(incompatible) == GARenderResult::Success && bridge.batchStatistics().batchPages == 1 &&
                  bridge.items()[0].objectId == 10,
              "Incompatible group batched");
        check(sync(frame) == GARenderResult::Success, "Restore compatible page");
    }
    first = bridge.items()[0].mesh;
    second = bridge.items()[1].mesh;
    auto removed = frame;
    removed.meshes.erase(removed.meshes.begin());
    check(sync(removed) == GARenderResult::Success && bridge.items()[0].objectId == 11 &&
              bridge.items()[1].mesh == second && bridge.batchMembers(first).empty(),
          "Leader deletion/retirement");
    check(sync(frame) == GARenderResult::Success, "Restore leader");
    auto reordered = frame;
    std::swap(reordered.meshes[0], reordered.meshes[1]);
    check(sync(reordered) == GARenderResult::Success && bridge.batchMembers(bridge.items()[0].mesh)[0] == 11 &&
              bridge.items()[1].mesh == second && bridge.batchStatistics().rebuiltPages == 1,
          "Within-page ordering");
    auto interleaved = frame;
    std::swap(interleaved.meshes[1], interleaved.meshes[2]);
    check(sync(interleaved) == GARenderResult::Success && bridge.batchStatistics().batchPages == 0 &&
              bridge.items().size() == 4 && bridge.items()[1].objectId == 20,
          "Noncontiguous group reordered");
    policy.maximumPageVertices = 5;
    check(sync(frame) == GARenderResult::Success && bridge.batchStatistics().batchPages == 0, "Vertex budget ignored");
    policy.maximumPageVertices = 6;
    policy.maximumPageMembers = 1;
    check(sync(frame) == GARenderResult::Success && bridge.batchStatistics().batchPages == 0, "Member budget ignored");
    policy.maximumPageMembers = 2;
    policy.maximumPageVertices = 0;
    check(sync(frame) == GARenderResult::InvalidArgument && bridge.items().size() == 4,
          "Invalid policy lost old frame");
    policy.maximumPageVertices = 6;
    check(sync(frame) == GARenderResult::Success, "Budget restore");
    policy.enabled = false;
    check(sync(frame) == GARenderResult::Success && bridge.items().size() == 4 &&
              bridge.batchStatistics().batchPages == 0,
          "Disable did not restore object draws");
    frame.meshes.clear();
    check(sync(frame) == GARenderResult::Success && backend.meshes.empty(), "Empty frame retained batch resources");
}
void normalColors()
{
    Backend backend;
    GARenderMeshBridge bridge(backend);
    ga::render::MeshFrame frame;
    frame.meshes = {{1, triangle()}};
    check(bridge.synchronize(frame) == GARenderResult::Success, "Color base fixture");
    auto base = bridge.items()[0].mesh;
    frame.meshes[0].normalColors = true;
    frame.meshes[0].showNormals = true;
    backend.failAt = backend.creates + 2;
    check(bridge.synchronize(frame) == GARenderResult::BackendError && bridge.items()[0].mesh == base &&
              bridge.items().size() == 1 && backend.meshes.size() == 1,
          "Colored overlay rollback");
    backend.failAt = 0;
    for (bool wireframe : {false, true})
    {
        frame.meshes[0].wireframe = wireframe;
        check(bridge.synchronize(frame) == GARenderResult::Success && bridge.items().size() == 2,
              "Normal color mapping");
        for (const auto& item : bridge.items())
        {
            check(item.shading == GARenderShading::WorldNormalColor && item.objectId == 1,
                  "Missing color mode on base/overlay");
            const auto& mesh = backend.meshes.at(item.mesh);
            check(mesh.normals.size() == mesh.xyz.size(), "Missing normal stream");
            for (std::size_t i = 0; i < mesh.normals.size(); i += 3)
                check(mesh.normals[i] == 0 && mesh.normals[i + 1] == 0 && mesh.normals[i + 2] == 1,
                      "Strided normal values");
        }
        const auto creates = backend.creates;
        frame.meshes[0].model.elements[12] = .2f;
        check(bridge.synchronize(frame) == GARenderResult::Success && backend.creates == creates,
              "Normal-color model update uploaded geometry");
    }
    const auto shadedCreates = backend.creates;
    frame.meshes[0].normalColors = false;
    check(bridge.synchronize(frame, GARenderShading::DirectionalLambert) == GARenderResult::Success &&
              backend.creates == shadedCreates && bridge.items()[0].shading == GARenderShading::DirectionalLambert &&
              bridge.items()[1].shading == GARenderShading::DirectionalLambert,
          "Lambert/normal-color switch should reuse normal attributes");
    check(bridge.synchronize(frame, static_cast<GARenderShading>(255)) == GARenderResult::InvalidArgument &&
              backend.creates == shadedCreates,
          "Unknown default shading allocated resources");
    check(bridge.synchronize(frame) == GARenderResult::Success && bridge.items()[0].shading == GARenderShading::Unlit,
          "Normal color toggle restore");
}
void normalLines()
{
    Backend backend;
    {
        GARenderMeshBridge bridge(backend);
        ga::render::MeshFrame frame;
        auto geometry = std::make_shared<ga::render::MeshGeometry>(*triangle());
        geometry->triangles[0].normal[2] = 4;
        geometry->triangles[1].normal[2] = 0;
        geometry->triangles[2].normal[0] = std::numeric_limits<float>::max();
        geometry->triangles[2].normal[1] = std::numeric_limits<float>::max();
        geometry->triangles[2].normal[2] = 0;
        frame.meshes = {{7, geometry}};
        check(bridge.synchronize(frame) == GARenderResult::Success, "Normal base upload");
        auto base = bridge.items()[0].mesh;
        frame.meshes[0].showNormals = true;
        for (bool throws : {false, true})
        {
            backend.failAt = backend.creates + 1;
            backend.throwFailure = throws;
            check(bridge.synchronize(frame) == GARenderResult::BackendError && bridge.items().size() == 1 &&
                      bridge.items()[0].mesh == base && backend.meshes.size() == 1,
                  "Normal toggle failure changed base");
        }
        backend.failAt = 0;
        check(bridge.synchronize(frame) == GARenderResult::Success && bridge.items().size() == 2 &&
                  bridge.items()[0].mesh == base,
              "Normal overlay allocation");
        auto normal = bridge.items()[1].mesh;
        const auto& lines = backend.meshes.at(normal);
        check(lines.primitive == GAPrimitiveType::Lines && lines.xyz.size() == 18 &&
                  lines.xyz[5] == ga::render::kNormalLength && lines.xyz[6] == lines.xyz[9] &&
                  lines.xyz[8] == lines.xyz[11],
              "Normalized or zero normal endpoint");
        const auto expected = ga::render::kNormalLength / std::sqrt(2.0f);
        check(std::abs(lines.xyz[15] - expected) < 1e-6f && std::abs(lines.xyz[16] - 1 - expected) < 1e-6f,
              "Large finite normals overflowed normalization");
        const auto creates = backend.creates;
        frame.meshes[0].model.elements[0] = 3;
        frame.meshes[0].model.elements[12] = 4;
        frame.meshes[0].color = {.1f, .2f, .3f, 1};
        check(bridge.synchronize(frame) == GARenderResult::Success && backend.creates == creates &&
                  bridge.items()[1].model.values[0] == 3 && bridge.items()[1].model.values[12] == 4 &&
                  bridge.items()[1].color[1] == .2f && bridge.items()[1].objectId == 7,
              "Normal state-only reuse/mapping");
        frame.meshes[0].wireframe = true;
        check(bridge.synchronize(frame) == GARenderResult::Success && bridge.items()[1].mesh == normal &&
                  bridge.items()[0].mesh != base && backend.creates == creates + 1,
              "Wireframe toggle replaced normals");
        base = bridge.items()[0].mesh;
        auto changed = frame;
        changed.meshes[0].geometry = triangle(2);
        for (bool throws : {false, true})
        {
            backend.failAt = backend.creates + 2;
            backend.throwFailure = throws;
            check(bridge.synchronize(changed) == GARenderResult::BackendError && backend.meshes.size() == 2 &&
                      bridge.items()[0].mesh == base && bridge.items()[1].mesh == normal,
                  "Overlay failure leaked staged base or destroyed committed pair");
        }
        backend.failAt = 0;
        auto invalid = std::make_shared<ga::render::MeshGeometry>(*geometry);
        invalid->triangles[0].normal[0] = std::numeric_limits<float>::quiet_NaN();
        changed.meshes[0].geometry = invalid;
        const auto beforeInvalid = backend.creates;
        check(bridge.synchronize(changed) == GARenderResult::InvalidArgument && backend.creates == beforeInvalid,
              "Invalid normal uploaded geometry");
        backend.meshes.erase(normal);
        check(bridge.synchronize(frame) == GARenderResult::Success && bridge.items()[0].mesh == base &&
                  bridge.items()[1].mesh != normal,
              "Invalid normal handle recovery");
        normal = bridge.items()[1].mesh;
        frame.meshes[0].showNormals = false;
        check(bridge.synchronize(frame) == GARenderResult::Success && bridge.items().size() == 1 &&
                  bridge.items()[0].mesh == base && !backend.isMeshValid(normal),
              "Normal toggle retirement");
        changed.meshes[0].showNormals = false;
        check(bridge.synchronize(changed) == GARenderResult::Success, "Unused normal rejected");
        frame.meshes[0].showNormals = true;
        check(bridge.synchronize(frame) == GARenderResult::Success, "Normal restore");
        auto removed = frame;
        removed.meshes.clear();
        check(bridge.synchronize(removed) == GARenderResult::Success && backend.meshes.empty(),
              "Removed display retained normal resource");
        check(bridge.synchronize(frame) == GARenderResult::Success, "Normal destructor fixture");
    }
    check(backend.meshes.empty(), "Normal destructor leaked resources");
}
} // namespace
int main()
{
    try
    {
        batching();
        toolpathLines();
        normalLines();
        normalColors();
        Backend backend;
        {
            GARenderMeshBridge bridge(backend);
            ga::render::MeshFrame frame;
            frame.meshes = {{7, triangle()}, {11, triangle(2)}};
            check(bridge.synchronize(frame) == GARenderResult::Success && backend.creates == 2, "Initial upload");
            auto first = bridge.items()[0].mesh, second = bridge.items()[1].mesh;
            check(first != 7 && second != 11, "Scene IDs reused as resource handles");
            check(backend.meshes.at(first).xyz == std::vector<float>({0, 0, 0, 1, 0, 0, 0, 1, 0}),
                  "Strided position copy");
            frame.meshes[0].color = {.1f, .2f, .3f, .4f};
            frame.meshes[0].model.elements[12] = 4;
            frame.viewProjection.elements[0] = 2;
            frame.meshes[0].batchGroup = 99;
            std::swap(frame.meshes[0], frame.meshes[1]);
            check(bridge.synchronize(frame) == GARenderResult::Success && backend.creates == 2, "State-only upload");
            check(bridge.items()[1].mesh == first && bridge.items()[1].objectId == 7 &&
                      bridge.items()[1].model.values[12] == 4 && bridge.items()[1].color[3] == .4f,
                  "Draw mapping/order");
            GARenderFrameInfo camera;
            check(backend.beginFrame(camera) == GARenderResult::Success &&
                      backend.draw(bridge.items().data(), bridge.items().size()) == GARenderResult::Success &&
                      backend.endFrame() == GARenderResult::Success && backend.submitted.size() == 2,
                  "Policy submission");
            const auto beforeUpdate = backend.creates;
            frame.meshes[0].geometry = triangle(2.5f);
            check(bridge.synchronize(frame) == GARenderResult::Success && backend.creates == beforeUpdate + 1 &&
                      bridge.items()[1].mesh == first && !backend.isMeshValid(second),
                  "Local update uploaded/replaced an unchanged peer");
            second = bridge.items()[0].mesh;
            auto bad = frame;
            bad.meshes.push_back(frame.meshes[0]);
            check(bridge.synchronize(bad) == GARenderResult::InvalidArgument && backend.creates == beforeUpdate + 1,
                  "Duplicate ID");
            bad = frame;
            bad.meshes[0].model.elements[0] = std::numeric_limits<float>::infinity();
            check(bridge.synchronize(bad) == GARenderResult::InvalidArgument, "Infinite transform");
            bad = frame;
            bad.meshes[0].geometry = triangle(std::numeric_limits<float>::quiet_NaN());
            check(bridge.synchronize(bad) == GARenderResult::InvalidArgument, "Nonfinite geometry");
            bad = frame;
            bad.meshes[0].geometry.reset();
            check(bridge.synchronize(bad) == GARenderResult::InvalidArgument, "Null geometry");
            // Failure on the second staged allocation must clean only the first new resource.
            auto changed = frame;
            changed.meshes[0].geometry = triangle(3);
            changed.meshes[1].geometry = triangle(4);
            for (bool throws : {false, true})
            {
                backend.throwFailure = throws;
                backend.failAt = backend.creates + 2;
                check(bridge.synchronize(changed) == GARenderResult::BackendError && backend.meshes.size() == 2 &&
                          bridge.items()[0].mesh == second && bridge.items()[1].mesh == first,
                      "Partial upload leaked/mutated");
            }
            backend.failAt = 0;
            changed.meshes.resize(1);
            check(bridge.synchronize(changed) == GARenderResult::Success && backend.meshes.size() == 1 &&
                      !backend.isMeshValid(first) && !backend.isMeshValid(second),
                  "Replace/delete retirement");
            changed.meshes[0].wireframe = true;
            check(bridge.synchronize(changed) == GARenderResult::Success, "Wireframe conversion");
            auto lineHandle = bridge.items()[0].mesh;
            const auto& line = backend.meshes.at(lineHandle);
            check(line.primitive == GAPrimitiveType::Lines &&
                      line.xyz == std::vector<float>({3, 0, 0, 4, 0, 0, 4, 0, 0, 3, 1, 0, 3, 1, 0, 3, 0, 0}),
                  "Wireframe edges");
            const auto creates = backend.creates;
            check(bridge.synchronize(changed) == GARenderResult::Success && backend.creates == creates,
                  "Wireframe reuse");
            backend.meshes.erase(lineHandle);
            check(bridge.synchronize(changed) == GARenderResult::Success && bridge.items()[0].mesh != lineHandle,
                  "Invalid resource not recreated");
            {
                GARenderMeshBridge other(backend);
                check(other.synchronize(changed) == GARenderResult::Success &&
                          other.items()[0].mesh != bridge.items()[0].mesh && backend.meshes.size() == 2,
                      "Bridge ID collision");
                other.clear();
                other.clear();
                check(backend.meshes.size() == 1, "Clear touched foreign resources");
            }
            changed.meshes[0].geometry = std::make_shared<ga::render::MeshGeometry>();
            check(bridge.synchronize(changed) == GARenderResult::Success && bridge.items().empty() &&
                      backend.meshes.empty(),
                  "Empty geometry retained resource");
            changed.meshes[0].geometry = triangle();
            check(bridge.synchronize(changed) == GARenderResult::Success, "Restore removed ID");
        }
        check(backend.meshes.empty(), "Destructor leaked resources");
        std::cout
            << "GA render resource bridge: reuse, policy draws, isolation, rollback, wireframe and cleanup passed\n";
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
