#include "GARandomDemoRecipe.h"

#ifdef GA_TEST_RANDOM_CGAL
#include "GACgalSpatialGeometryAdapter.h"
#include "GACgalSpatialMotionAdapter.h"
#include "GARandomDemoController.h"
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <locale>
#include <stdexcept>
#include <string_view>

namespace
{
void check(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

void generation()
{
    const auto recipe = gaRandomDemoRecipe();
    check(recipe.stock && recipe.operand && recipe.motion.waypoints.size() == 64 &&
              recipe.motion.policy.maximumSamples == 64 && recipe.motion.operations.empty() &&
              recipe.motion.policy.mode == GASpatialPoseSequenceMode::IndependentPlacements,
          "Default random recipe is incomplete");
    // Two steps with seed 42 distinguish local from world rotation composition.
    const auto second = recipe.motion.waypoints.at(1);
    const auto& q = second.rotation;
    check(std::abs(second.translation.x + .0022887779218817043) < 1e-13 &&
              std::abs(second.translation.y + .003795070164789225) < 1e-13 &&
              std::abs(second.translation.z - .0317237655519796) < 1e-13 &&
              std::abs(q.x + .01164005363532812) < 1e-13 && std::abs(q.y - .01882635397859451) < 1e-13 &&
              std::abs(q.z - .02166372484627032) < 1e-13 && std::abs(q.w - .9995202652137797) < 1e-13,
          "Random draw order or local rotation composition changed");
    GARandomDemoSettings settings;
    settings.poses = GARandomDemoSettings::MaximumPoses;
    settings.translationLimit = .1;
    const auto bounded = gaRandomDemoRecipe(settings);
    const auto repeated = gaRandomDemoRecipe(settings);
    check(bounded.motion.waypoints.size() == settings.poses, "Maximum pose count truncated");
    for (std::size_t i = 0; i < settings.poses; ++i)
    {
        const auto& pose = bounded.motion.waypoints[i];
        const auto& again = repeated.motion.waypoints[i];
        const auto t = pose.translation, u = again.translation;
        const auto a = pose.rotation, b = again.rotation;
        check(t.x == u.x && t.y == u.y && t.z == u.z && a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w,
              "Same seed produced different absolute poses");
        check(std::abs(t.x) <= settings.translationLimit && std::abs(t.y) <= settings.translationLimit &&
                  std::abs(t.z) <= settings.translationLimit, "Random walk escaped bounds");
        check(std::abs(a.x*a.x + a.y*a.y + a.z*a.z + a.w*a.w - 1) < 1e-12, "Quaternion drift");
    }
    ++settings.seed;
    settings.poses = 1;
    check(gaRandomDemoRecipe(settings).motion.waypoints.front().translation.x !=
              bounded.motion.waypoints.front().translation.x, "Seed ignored");
    settings.translationStep = settings.rotationDegrees = 0;
    const auto stationary = gaRandomDemoRecipe(settings).motion.waypoints.front();
    check(stationary.translation.x == 0 && stationary.translation.y == 0 && stationary.translation.z == 0 &&
              stationary.rotation.x == 0 && stationary.rotation.y == 0 && stationary.rotation.z == 0 &&
              stationary.rotation.w == 1, "Zero steps changed pose");
}

void invalid(GARandomDemoSettings settings)
{
    try
    {
        (void)gaRandomDemoRecipe(settings);
    }
    catch (const std::invalid_argument&)
    {
        return;
    }
    throw std::runtime_error("Invalid random settings accepted");
}

void rejected(std::string text)
{
    bool caught = false;
    try
    {
        (void)gaReadRandomDemoReplay(text);
    }
    catch (const std::exception&)
    {
        caught = true;
    }
    check(caught, "Malformed replay accepted");
}
struct Comma : std::numpunct<char>
{
    char do_decimal_point() const override
    {
        return ',';
    }
};

void replayFormat()
{
    auto recipe = gaRandomDemoRecipe({.poses = 3});
    recipe.settings.seed = 91;
    recipe.motion.waypoints.front().translation.x = .12345678901234567;
    const auto text = gaRandomDemoReplay(recipe);
    const auto old = std::locale();
    std::locale::global(std::locale(old, new Comma));
    const auto decoded = gaReadRandomDemoReplay(text);
    const auto encoded = gaRandomDemoReplay(decoded);
    std::locale::global(old);
    check(encoded == text && decoded.motion.waypoints.front().translation.x == recipe.motion.waypoints.front().translation.x,
          "Replay lost an explicit pose or used the process locale");
    rejected("");
    rejected(text + "garbage");
    rejected(text.substr(0, text.size() / 2));
    rejected("GA_RANDOM_DEMO 9");
    rejected("GA_RANDOM_DEMO 1\n4294967296 3 0 .04 .65 15");
    rejected("GA_RANDOM_DEMO 1\n0 16385 0 .04 .65 15");
    rejected("GA_RANDOM_DEMO 1\n0 1 0 .04 .65 15\nSTOCK\n3 3\n0 0 0 0 1 0 0 0 1\n0 1 3");
    rejected(std::string(GAMaximumRandomReplayBytes + 1, ' '));
    auto bad = text;
    const auto pose = bad.find("POSES\n") + 6;
    bad.replace(pose, bad.find('\n', pose) - pose, "0 0 0 0 0 0 0");
    rejected(bad);
}

#ifdef GA_TEST_RANDOM_CGAL
std::vector<std::array<float, 3>> vertices(const ga::render::MeshFrame& frame)
{
    std::vector<std::array<float, 3>> points;
    for (const auto& mesh : frame.meshes)
        for (const auto& vertex : mesh.geometry->triangles)
            points.push_back({vertex.position[0], vertex.position[1], vertex.position[2]});
    std::sort(points.begin(), points.end());
    return points;
}
void cuts()
{
    GARandomDemoSettings settings;
    settings.poses = 3;
    GASpatialPreviewSession preview(std::make_shared<GACgalSpatialGeometryAdapter>(), {}, {},
                                    std::make_shared<GACgalSpatialMotionAdapter>());
    GARandomDemoController demo(preview);
    const auto drain = [&]
    {
        while (preview.pending() || demo.active())
        {
            preview.poll();
            demo.advance();
            preview.wait();
        }
        check(demo.error().empty() && preview.error().empty(), "Random recipe failed in preview");
    };
    check(!demo.start({.poses = 0}) && !demo.error().empty() && !preview.pending(), "Invalid demo started");
    check(demo.start(settings), "Random demo start failed");
    check(!demo.start(settings), "Active random demo replaced");
    check(demo.report().status == GADemoRunStatus::Running && demo.report().metadata.scenario == "random" &&
              !std::get<bool>(demo.report().metadata.parameters.at("replayed")), "Generated run marked as replay");
    const auto accepted = demo.replayText();
    check(!demo.replay(accepted), "Concurrent replay replaced an active run");
    demo.cancel();
    drain();
    check(preview.poseState().status == GASpatialPreviewPoseStatus::Idle, "Cancelled load started cutting");
    check(demo.report().status == GADemoRunStatus::Cancelled &&
              demo.report().phaseWallMs.at(static_cast<std::size_t>(GADemoRunStage::Loading)) &&
              !demo.report().phaseWallMs.at(static_cast<std::size_t>(GADemoRunStage::Cutting)),
          "Cancelled load recorded cuts");
    check(demo.replayText() == accepted, "Cancellation dropped the accepted input");
    check(demo.start(settings), "Random demo restart failed");
    drain();
    check(preview.frame().meshes.size() == 8, "Random demo did not publish the requested octree partition");
    const auto state = preview.poseState();
    check(state.status == GASpatialPreviewPoseStatus::Completed && state.report && state.published == settings.poses &&
              state.report->publishedOperations.placements == settings.poses &&
              state.report->publishedOperations.convexTranslations == 0 && state.report->totals.booleans > 0,
          "Generated poses did not execute as independent CGAL differences");
    const auto reference = vertices(preview.frame());
    check(!demo.replay("broken") && demo.replayText() == accepted && vertices(preview.frame()) == reference,
          "Malformed replay changed the accepted input or preview");
    check(demo.report().status == GADemoRunStatus::Completed && demo.report().requestToSettledMs,
          "A rejected replay replaced the completed report");
    auto saved = gaReadRandomDemoReplay(accepted);
    ++saved.settings.seed;
    check(demo.replay(gaRandomDemoReplay(saved)), "Replay of stored geometry rejected");
    drain();
    check(demo.report().status == GADemoRunStatus::Completed &&
              std::get<bool>(demo.report().metadata.parameters.at("replayed")) &&
              std::get<std::uint64_t>(demo.report().metadata.parameters.at("seed")) == saved.settings.seed &&
              demo.report().phaseWallMs.at(static_cast<std::size_t>(GADemoRunStage::Recipe)) &&
              !demo.report().phaseWallMs.at(static_cast<std::size_t>(GADemoRunStage::Planning)),
          "Replay report lost the stored seed or recorded planning");
    check(preview.poseState().published == settings.poses && vertices(preview.frame()) == reference,
          "Replayed CGAL cuts differ from the original");
    struct ReplayFile
    {
        std::filesystem::path path =
            std::filesystem::temp_directory_path() /
            ("ga-random-replay-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
             ".garandom");
        ~ReplayFile()
        {
            std::error_code ec;
            std::filesystem::remove(path, ec);
        }
        void write(std::string_view value)
        {
            std::ofstream out(path, std::ios::binary);
            out << value;
            check(bool(out), "Replay fixture write failed");
        }
    } file;
    file.write(accepted);
    check(gaRandomDemoReplay(gaReadRandomDemoReplayFile(file.path)) == accepted, "File parser changed old format");
    std::stop_source stop;
    stop.request_stop();
    bool cancelled = false;
    try
    {
        (void)gaReadRandomDemoReplay(accepted, stop.get_token());
    }
    catch (const std::runtime_error&)
    {
        cancelled = true;
    }
    check(cancelled, "Random parser ignored stop token");
    std::filesystem::resize_file(file.path, GAMaximumRandomReplayBytes + 1);
    bool oversized = false;
    try
    {
        (void)gaReadRandomDemoReplayFile(file.path);
    }
    catch (const std::invalid_argument&)
    {
        oversized = true;
    }
    check(oversized, "Random file ignored smaller byte budget");
    file.write(accepted);
    check(demo.replayFile(file.path), "Background random replay rejected");
    check(!demo.replayFile(file.path) && !demo.start(settings), "Background random accepted concurrent request");
    drain();
    check(vertices(preview.frame()) == reference && demo.replayText() == accepted,
          "Background random replay changed geometry or actual input");
    check(demo.report().status == GADemoRunStatus::Completed &&
              std::get<std::uint64_t>(demo.report().metadata.parameters.at("seed")) == settings.seed &&
              demo.report().phaseWallMs[static_cast<std::size_t>(GADemoRunStage::Recipe)],
          "Background random metadata/timing lost");
}
#endif
} // namespace

int main([[maybe_unused]] int argc, [[maybe_unused]] char** argv)
{
    try
    {
#ifdef GA_TEST_RANDOM_CGAL
        if (argc == 2 && std::string_view(argv[1]) == "--cuts")
        {
            cuts();
            return 0;
        }
#endif
        generation();
        replayFormat();
        invalid({.poses = 0});
        invalid({.poses = GARandomDemoSettings::MaximumPoses + 1});
        invalid({.partitionDepth = 4});
        invalid({.translationStep = -1});
        invalid({.translationLimit = 0});
        invalid({.rotationDegrees = std::numeric_limits<double>::quiet_NaN()});
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
