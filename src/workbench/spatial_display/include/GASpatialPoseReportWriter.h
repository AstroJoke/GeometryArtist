#pragma once
#include "GASpatialPreviewSession.h"

// Pure formatting/aggregation: no Qt, filesystem, geometry mutation or unbounded step log storage.
bool gaPoseReportTerminal(GASpatialPreviewPoseStatus status) noexcept;
void gaAccumulatePoseTimings(GASpatialPoseTimings& totals, const GASpatialStepReport& step);
std::string gaPoseReportJson(const GASpatialPreviewPoseState& state);
std::string gaPoseReportMarkdown(const GASpatialPreviewPoseState& state);

// One row per retained step, sorted by descending latency.
std::string gaPoseReportCsv(const GASpatialPreviewPoseState& state);
