#pragma once
#include "GASpatialPreviewSession.h"

// Pure formatting/aggregation: no Qt, filesystem, geometry mutation or unbounded step log storage.
bool gaPoseReportTerminal(GASpatialPreviewPoseStatus status) noexcept;
void gaAccumulatePoseTimings(GASpatialPoseTimings& totals, const GASpatialStepReport& step);
std::string gaPoseReportJson(const GASpatialPreviewPoseState& state);
std::string gaPoseReportMarkdown(const GASpatialPreviewPoseState& state);
