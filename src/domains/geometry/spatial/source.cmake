# Follow GA: manifests list files; CMakeLists.txt owns targets and dependencies.
set(GA_SPATIAL_SCENE_PUBLIC_HEADERS
    include/GASpatialConstants.h
    include/GASpatialGrid.h
    include/GASpatialOctree.h
    include/GASpatialSubdivisionPolicy.h
)
set(GA_SPATIAL_SCENE_SOURCES
    src/GASpatialGrid.cpp
    src/GASpatialOctree.cpp
    src/GASpatialSubdivisionPolicy.cpp
)
set(GA_SPATIAL_SCENE_OCTREE_TEST_SOURCES
    tests/GASpatialOctreeTests.cpp
)
set(GA_SPATIAL_SCENE_POLICY_TEST_SOURCES tests/GASpatialSubdivisionPolicyTests.cpp)
