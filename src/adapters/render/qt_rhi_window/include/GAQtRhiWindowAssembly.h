#pragma once
#include "GAQtRhiAssembly.h"
// Borrow a configured QWindow; its native handle and Vulkan instance outlive this backend.
class GAQtRhiWindowAssembly final : public GAQtRhiAssembly
{
public:
    GAQtRhiWindowAssembly(QWindow& window, GARenderBackend backend, GAQtRhiRenderPolicy policy = {},
                          bool captureFrames = false);
};
