set(GA_RENDER_MESH_BRIDGE_HEADERS
    include/GARenderMeshBridge.h
    include/GARenderFrameSession.h
    include/GARenderBatchStatistics.h
)
set(GA_RENDER_MESH_BRIDGE_PRIVATE_HEADERS src/GARenderBatchCache.h)
set(GA_RENDER_MESH_BRIDGE_SOURCES
    src/GARenderMeshBridge.cpp
    src/GARenderFrameSession.cpp
    src/GARenderBatchCache.cpp
)
set(GA_RENDER_MESH_BRIDGE_TEST_SOURCES tests/GARenderMeshBridgeTests.cpp)
set(GA_RENDER_FRAME_SESSION_TEST_SOURCES tests/GARenderFrameSessionTests.cpp)
