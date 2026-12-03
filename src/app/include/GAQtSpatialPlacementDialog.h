#pragma once
#include "GASpatialPlacementSettings.h"

#include <optional>
class QWidget;
std::optional<GASpatialPlacementSettings> gaRequestSpatialPlacement(QWidget* parent, bool stock = false);
