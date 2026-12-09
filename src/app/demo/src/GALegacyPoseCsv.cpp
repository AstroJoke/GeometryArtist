#include "GALegacyPoseCsv.h"

#include "GADemoReplayInput.h"
#include "GAPoseSampling.h"

#include <array>
#include <charconv>
#include <cmath>
#include <stdexcept>

namespace
{
constexpr std::string_view Utf8Bom = "\xef\xbb\xbf";
constexpr std::string_view HeaderV1 = "id,tx,ty,tz,qx,qy,qz,qw,cut";
constexpr std::string_view HeaderV2 = "id,tx,ty,tz,qx,qy,qz,qw,cut,sweep";
constexpr std::size_t FieldsV1 = 9, FieldsV2 = 10, FirstPoseField = 1, PoseFields = 7;
constexpr std::size_t CutField = 8, SweepField = 9, MaximumTokenBytes = 64;
void require(bool condition, const char* message)
{
    if (!condition)
        throw std::invalid_argument(message);
}
std::string_view line(std::string_view& text)
{
    const auto end = text.find('\n');
    auto value = text.substr(0, end);
    text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
    if (value.ends_with('\r'))
        value.remove_suffix(1);
    return value;
}
template <class T> T number(std::string_view value)
{
    require(!value.empty() && value.size() <= MaximumTokenBytes, "Invalid legacy CSV numeric field length");
    T result{};
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result);
    require(parsed.ec == std::errc{} && parsed.ptr == value.data() + value.size(), "Invalid legacy CSV number");
    return result;
}
bool flag(std::string_view value)
{
    require(value == "0" || value == "1", "Legacy CSV flags must be 0 or 1");
    return value == "1";
}
void validate(const GALegacyPoseRow& row)
{
    const auto& p = row.pose;
    require(std::isfinite(p.translation.x) && std::isfinite(p.translation.y) && std::isfinite(p.translation.z),
            "Nonfinite legacy CSV translation");
    (void)ga::coordinates::normalized(p.rotation);
}
} // namespace
GALegacyPoseCsv gaReadLegacyPoseCsv(std::string_view text, std::stop_token token)
{
    ga::demo::checkReplayCancelled(token);
    require(text.size() <= GAMaximumDemoReplayBytes, "Legacy CSV exceeds byte budget");
    if (text.starts_with(Utf8Bom))
        text.remove_prefix(Utf8Bom.size());
    const auto header = line(text);
    require(header == HeaderV1 || header == HeaderV2, "Unsupported legacy pose CSV header");
    GALegacyPoseCsv result;
    result.version = header == HeaderV2 ? 2 : 1;
    const auto count = result.version == 2 ? FieldsV2 : FieldsV1;
    while (!text.empty())
    {
        ga::demo::checkReplayCancelled(token);
        require(result.rows.size() < GAMaximumDemoReplayOperations, "Legacy CSV exceeds row budget");
        auto rowText = line(text);
        std::array<std::string_view, FieldsV2> fields;
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto comma = rowText.find(',');
            require((i + 1 == count) == (comma == std::string_view::npos), "Invalid legacy CSV column count");
            fields[i] = rowText.substr(0, comma);
            if (comma != std::string_view::npos)
                rowText.remove_prefix(comma + 1);
        }
        require(number<std::size_t>(fields[0]) == result.rows.size(), "Legacy CSV IDs must be contiguous from zero");
        std::array<double, PoseFields> values;
        for (std::size_t i = 0; i < values.size(); ++i)
        {
            values[i] = number<double>(fields[FirstPoseField + i]);
            require(std::isfinite(values[i]), "Nonfinite legacy CSV pose");
        }
        GALegacyPoseRow row{{{values[0], values[1], values[2]}, {values[3], values[4], values[5], values[6]}},
                            flag(fields[CutField]),
                            result.version == 2 && flag(fields[SweepField])};
        validate(row);
        if (row.sweep)
        {
            require(row.cut && !result.rows.empty(), "Legacy sweep needs a predecessor and enabled cut");
            require(ga::coordinates::sameOrientation(result.rows.back().pose.rotation, row.pose.rotation),
                    "Legacy translation sweep cannot rotate");
        }
        result.rows.push_back(row);
    }
    require(!result.rows.empty(), "Empty legacy pose CSV");
    return result;
}
namespace
{
GACuttingDemoRecipe applyTrajectory(GACuttingDemoRecipe base, const GALegacyPoseCsv& csv,
                                    GALegacyPoseReplayMode mode, std::stop_token token)
{
    require(csv.version == 1 || csv.version == 2, "Unsupported legacy CSV version");
    require(!csv.rows.empty() && csv.rows.size() <= GAMaximumDemoReplayOperations, "Invalid legacy pose count");
    GASpatialPreviewMotion motion;
    // Replacing a path must retain the template's declared geometry/pose input policy.
    motion.sourcePrecision = base.motion.sourcePrecision;
    motion.posePrecision = base.motion.posePrecision;
    const bool staticCuts = mode == GALegacyPoseReplayMode::StaticCuts;
    motion.policy.mode = staticCuts ? GASpatialPoseSequenceMode::IndependentPlacements
                                    : GASpatialPoseSequenceMode::ExplicitOperations;
    motion.policy.maximumSamples = GAMaximumDemoReplayOperations;
    if (staticCuts)
        motion.waypoints.reserve(csv.rows.size());
    else
        motion.operations.reserve(csv.rows.size());
    for (std::size_t i = 0; i < csv.rows.size(); ++i)
    {
        const auto& row = csv.rows[i];
        ga::demo::checkReplayCancelled(token);
        validate(row);
        if (staticCuts)
        {
            require(row.cut && !row.sweep, "Static CSV replay requires cut=1 and sweep=0 on every row");
            motion.waypoints.push_back(row.pose);
        }
        else
        {
            GASpatialPoseOperation op{row.pose, GASpatialMotionOperation::Placement, {}, row.cut};
            if (row.sweep)
            {
                require(mode == GALegacyPoseReplayMode::TranslationSweeps, "Legacy placement replay requires sweep=0");
                require(csv.version == 2 && i > 0 && row.cut, "Legacy sweep needs v2, a predecessor and enabled cut");
                const auto& previous = csv.rows[i - 1].pose;
                require(ga::coordinates::sameOrientation(previous.rotation, row.pose.rotation),
                        "Legacy translation sweep cannot rotate");
                op.pose.translation = previous.translation;
                op.operation = GASpatialMotionOperation::ConvexTranslation;
                op.translationEndpoints = GASpatialTranslationEndpoints{previous.translation, row.pose.translation};
            }
            motion.operations.push_back(op);
        }
    }
    // Describe the CSV trajectory and retain the template scenario as provenance.
    const auto scenario = base.metadata.scenario;
    const auto scenarioName = staticCuts ? "legacy_static_csv"
                            : mode == GALegacyPoseReplayMode::TranslationSweeps ? "legacy_motion_csv" : "legacy_placement_csv";
    base.metadata = {scenarioName,
                     {{"base_scenario", scenario},
                      {"legacy_csv_version", std::uint64_t(csv.version)},
                      {"legacy_csv_rows", std::uint64_t(csv.rows.size())},
                      {"replayed", true},
                      {"legacy_bundle_hashes_verified", false}}};
    base.motion = std::move(motion);
    return base;
}
} // namespace

GACuttingDemoRecipe gaApplyLegacyStaticPoses(GACuttingDemoRecipe base, const GALegacyPoseCsv& csv, std::stop_token token)
{
    return applyTrajectory(std::move(base), csv, GALegacyPoseReplayMode::StaticCuts, token);
}

GACuttingDemoRecipe gaApplyLegacyPlacementPoses(GACuttingDemoRecipe base, const GALegacyPoseCsv& csv, std::stop_token token)
{
    return applyTrajectory(std::move(base), csv, GALegacyPoseReplayMode::Placements, token);
}

GACuttingDemoRecipe gaApplyLegacyMotionPoses(GACuttingDemoRecipe base, const GALegacyPoseCsv& csv, std::stop_token token)
{
    return applyTrajectory(std::move(base), csv, GALegacyPoseReplayMode::TranslationSweeps, token);
}
