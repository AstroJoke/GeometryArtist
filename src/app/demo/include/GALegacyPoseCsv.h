#pragma once
#include "GADemoReplay.h"

#include <vector>

enum class GALegacyPoseReplayMode { StaticCuts, Placements, TranslationSweeps };

struct GALegacyPoseRow
{
    ga::coordinates::RigidPose pose;
    bool cut = true, sweep = false;
};
struct GALegacyPoseCsv
{
    unsigned version = 1;
    std::vector<GALegacyPoseRow> rows;
};
// Parsing validates the pose and preserves its original coefficients.
GALegacyPoseCsv gaReadLegacyPoseCsv(std::string_view text, std::stop_token token = {});
// Each row becomes an independent placement of the template cutter in world coordinates.
GACuttingDemoRecipe gaApplyLegacyStaticPoses(GACuttingDemoRecipe base, const GALegacyPoseCsv& csv,
                                           std::stop_token token = {});
GACuttingDemoRecipe gaApplyLegacyPlacementPoses(GACuttingDemoRecipe base, const GALegacyPoseCsv& csv,
                                               std::stop_token token = {});
// A marked sweep joins the preceding position to this cutting pose in scene coordinates.
GACuttingDemoRecipe gaApplyLegacyMotionPoses(GACuttingDemoRecipe base, const GALegacyPoseCsv& csv,
                                             std::stop_token token = {});
