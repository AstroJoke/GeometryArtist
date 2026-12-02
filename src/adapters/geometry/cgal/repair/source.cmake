set(GA_MESH_REPAIR_HEADERS ${CMAKE_CURRENT_LIST_DIR}/include/GACgalMeshInputRepairer.h)
set(GA_MESH_REPAIR_PRIVATE_HEADERS ${CMAKE_CURRENT_LIST_DIR}/src/GACgalMeshRepairInternal.h)
set(GA_MESH_REPAIR_SOURCES
    ${CMAKE_CURRENT_LIST_DIR}/src/GACgalMeshInputRepairer.cpp
    ${CMAKE_CURRENT_LIST_DIR}/src/GACgalSelfIntersectionRepair.cpp
)
set(GA_MESH_REPAIR_TESTS ${CMAKE_CURRENT_LIST_DIR}/tests/GACgalMeshInputRepairTests.cpp)
