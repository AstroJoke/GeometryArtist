#pragma once
#ifdef GA_APP_SPATIAL_PREVIEW
#include "GAHelicalMeshSession.h"

#include <optional>
class QWidget;
std::optional<GAHelicalMeshRequest> gaRequestHelicalMesh(QWidget* parent);
#endif
