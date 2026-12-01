cmake_minimum_required(VERSION 3.20)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(GASpatialScene LANGUAGES CXX)
    include(CTest)
endif()
include("${CMAKE_CURRENT_SOURCE_DIR}/source.cmake")

# A relocatable module must not probe host targets or include sibling build scripts.
add_library(gaSpatialSceneContracts INTERFACE)
add_library(GeometryArtist::SpatialSceneContracts ALIAS gaSpatialSceneContracts)
target_compile_features(gaSpatialSceneContracts INTERFACE cxx_std_20)
target_include_directories(gaSpatialSceneContracts INTERFACE
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<INSTALL_INTERFACE:include>")
# Headers are listed for IDEs; linking Contracts alone does not provide core implementations.
target_sources(gaSpatialSceneContracts INTERFACE
    ${GA_SPATIAL_SCENE_PUBLIC_HEADERS})

add_library(gaSpatialSceneCore STATIC ${GA_SPATIAL_SCENE_SOURCES})
add_library(GeometryArtist::SpatialSceneCore ALIAS gaSpatialSceneCore)
add_library(SpatialScene::Core ALIAS gaSpatialSceneCore) # Existing source-build compatibility.
target_link_libraries(gaSpatialSceneCore PUBLIC GeometryArtist::SpatialSceneContracts)
set_target_properties(gaSpatialSceneCore PROPERTIES POSITION_INDEPENDENT_CODE ON
    CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
    AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
if(MSVC)
    target_compile_options(gaSpatialSceneCore PRIVATE /utf-8 /fp:strict)
else()
    target_compile_options(gaSpatialSceneCore PRIVATE -fno-fast-math -ffp-contract=off)
endif()
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES
    ${GA_SPATIAL_SCENE_PUBLIC_HEADERS} ${GA_SPATIAL_SCENE_SOURCES})

if(BUILD_TESTING)
    add_executable(gaSpatialOctreeTests ${GA_SPATIAL_SCENE_OCTREE_TEST_SOURCES})
    add_executable(gaSpatialSubdivisionPolicyTests ${GA_SPATIAL_SCENE_POLICY_TEST_SOURCES})
    add_executable(gaSpatialGridTests ${GA_SPATIAL_SCENE_GRID_TEST_SOURCES})
    foreach(target gaSpatialOctreeTests gaSpatialSubdivisionPolicyTests gaSpatialGridTests)
        target_link_libraries(${target} PRIVATE GeometryArtist::SpatialSceneCore)
        set_target_properties(${target} PROPERTIES CXX_EXTENSIONS OFF
            AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
        if(MSVC)
            target_compile_options(${target} PRIVATE /utf-8)
        endif()
    endforeach()
    add_test(NAME spatial_scene_octree COMMAND gaSpatialOctreeTests)
    add_test(NAME spatial_scene_subdivision_policy COMMAND gaSpatialSubdivisionPolicyTests)
    add_test(NAME spatial_scene_halfspaces COMMAND gaSpatialGridTests)
endif()
