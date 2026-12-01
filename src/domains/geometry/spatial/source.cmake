# Follow GA: manifests list files; CMakeLists.txt owns targets and dependencies.
set(GA_SPATIAL_SCENE_PUBLIC_HEADERS
    include/GASpatialConstants.h
    include/GASpatialHalfspaceFilter.h
    include/GASpatialGrid.h
    include/GASpatialOctree.h
    include/GASpatialSubdivisionPolicy.h
)
set(GA_SPATIAL_SCENE_SOURCES
    src/GASpatialHalfspaceFilter.cpp
    src/GASpatialGrid.cpp
    src/GASpatialOctree.cpp
    src/GASpatialSubdivisionPolicy.cpp
)
set(GA_SPATIAL_SCENE_OCTREE_TEST_SOURCES
    tests/GASpatialOctreeTests.cpp
)
set(GA_SPATIAL_SCENE_POLICY_TEST_SOURCES tests/GASpatialSubdivisionPolicyTests.cpp)
set(GA_SPATIAL_SCENE_GRID_TEST_SOURCES tests/GASpatialGridTests.cpp)
