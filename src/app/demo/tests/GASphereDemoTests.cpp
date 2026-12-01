#include "GACgalSpatialGeometryAdapter.h"
#include "GACgalSpatialMotionAdapter.h"
#include "GASpatialPoseReportWriter.h"
#include "GASphereDemoController.h"

#include <chrono>
#include <cmath>
#include <iostream>
#include <numbers>
#include <stdexcept>

namespace
{
void check(bool ok, const char* message)
{
    if (!ok)
        throw std::runtime_error(message);
}
void drain(GASpatialPreviewSession& preview, GASphereDemoController& demo)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(90);
    while (preview.pending() || demo.active())
    {
        check(std::chrono::steady_clock::now() < deadline, "Sphere demo timeout");
        preview.poll();
        demo.advance();
        preview.wait();
    }
    check(demo.error().empty() && preview.error().empty(), "Sphere workflow error");
}
double volume(const ga::render::MeshFrame& frame)
{
    double sum = 0;
    for (const auto& draw : frame.meshes)
    {
        const auto& vertices = draw.geometry->triangles;
        for (std::size_t i = 0; i < vertices.size(); i += 3)
        {
            const auto *a = vertices[i].position, *b = vertices[i + 1].position, *c = vertices[i + 2].position;
            sum += (double(a[0]) * (double(b[1]) * c[2] - double(b[2]) * c[1]) +
                    double(a[1]) * (double(b[2]) * c[0] - double(b[0]) * c[2]) +
                    double(a[2]) * (double(b[0]) * c[1] - double(b[1]) * c[0])) /
                   6;
        }
    }
    return sum;
}
void verify(const ga::render::MeshFrame& frame)
{
    constexpr double Radius = 0.65, Tolerance = 2e-6;
    const auto recipe = gaSphereDemoRecipe();
    check(!frame.meshes.empty(), "Sphere was completely removed");
    for (const auto& draw : frame.meshes)
        for (const auto& v : draw.geometry->triangles)
            for (const auto& pose : recipe.motion.waypoints)
            {
                const auto n = pose.translation;
                check((n.x * v.position[0] + n.y * v.position[1] + n.z * v.position[2]) / Radius <= Radius + Tolerance,
                      "Output extends beyond a tangent plane");
            }
    const double v = volume(frame);
    check(v > 4 * std::numbers::pi * Radius * Radius * Radius / 3 - Tolerance && v < 1.5,
          "Cut sphere volume is incorrect or connecting poses removed its interior");
}
} // namespace
int main()
{
    try
    {
        for (unsigned level = 1; level <= GASphereDemoSettings::LevelCount; ++level)
        {
            const auto recipe = gaSphereDemoRecipe({level, 0});
            check(recipe.motion.waypoints.size() == (std::size_t(32) << (level - 1)), "Wrong level count");
        }
        double reference = 0;
        for (unsigned depth : {0u, 1u})
        {
            GASpatialPreviewSession preview(std::make_shared<GACgalSpatialGeometryAdapter>(), {}, {},
                                            std::make_shared<GACgalSpatialMotionAdapter>());
            GASphereDemoController demo(preview);
            check(!demo.start({0, 0}) && !preview.pending(), "Invalid level modified preview");
            check(!demo.start({1, 4}) && !preview.pending(), "Invalid depth modified preview");
            check(demo.start({1, depth}), "Sphere start failed");
            check(!demo.start(), "Active demo replaced");
            drain(preview, demo);
            const auto& run = demo.report();
            check(run.status == GADemoRunStatus::Completed && run.metadata.scenario == "sphere" &&
                      std::get<std::uint64_t>(run.metadata.parameters.at("cutting_planes")) == 32 &&
                      std::get<std::uint64_t>(run.metadata.parameters.at("partition_depth")) == depth &&
                      run.phaseWallMs.at(static_cast<std::size_t>(GADemoRunStage::Partitioning)).has_value() == (depth > 0) &&
                      run.requestToSettledMs.has_value(), "Sphere settings or phase timings are incorrect");
            const auto report = preview.poseState();
            check(report.status == GASpatialPreviewPoseStatus::Completed && report.published == 32 &&
                      report.planned == 32,
                  "Independent cuts were not published exactly once");
            const auto json = gaPoseReportJson(report);
            check(json.find("independent_placements") != std::string::npos &&
                      json.find("\"translation_step\": null") != std::string::npos &&
                      json.find("\"rotation_step_radians\": null") != std::string::npos &&
                      json.find("\"maximum_segments\": null") != std::string::npos &&
                      json.find("\"maximum_samples\": 32}") != std::string::npos,
                  "Report describes interpolation");
            verify(preview.frame());
            const double v = volume(preview.frame());
            if (!depth)
                reference = v;
            else
                check(std::abs(v - reference) < 2e-6 && preview.frame().meshes.size() == 8,
                      "Partitioned and unpartitioned results disagree");
            check(demo.start({1, depth}), "Restart failed");
            demo.cancel();
            drain(preview, demo);
            check(preview.poseState().published == 32, "Cancelled loading started a new cut sequence");
            verify(preview.frame()); // Unpublished replacement retained the previous sphere.
        }
        std::cout << "Sphere independent cuts and partitioned workflow passed\n";
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
