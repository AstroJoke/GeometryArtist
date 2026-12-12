#include "GAQtRhiWindowAssembly.h"
GAQtRhiWindowAssembly::GAQtRhiWindowAssembly(QWindow& window, GARenderBackend backend, GAQtRhiRenderPolicy policy,
                                             bool captureFrames)
    : GAQtRhiAssembly(backend, policy, &window, captureFrames)
{
}
