#pragma once
#ifdef GA_APP_SPATIAL_PREVIEW
#include "IGAMeshInputRepairer.h"

#include <optional>
class QWidget;
std::optional<GAMeshInputRepairOptions> gaRequestMeshRepair(QWidget* parent, bool forExport = true);
#endif
