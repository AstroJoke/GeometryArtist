#pragma once
#include "GAPoseCutSettings.h"

#include <optional>
class QWidget;
std::optional<GAPoseCutSettings> gaRequestPoseCut(QWidget* parent);
