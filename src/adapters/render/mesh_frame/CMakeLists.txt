cmake_minimum_required(VERSION 3.20)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(GAMeshRender LANGUAGES CXX)
    include(CTest)
endif()

include("${CMAKE_CURRENT_SOURCE_DIR}/source.cmake")

# The standalone C++ contract neither discovers nor links Qt.
add_library(gaMeshRenderContracts INTERFACE)
add_library(GeometryArtist::MeshRenderContracts ALIAS gaMeshRenderContracts)
add_library(GA::RenderContract ALIAS gaMeshRenderContracts)
target_compile_features(gaMeshRenderContracts INTERFACE cxx_std_20)
target_include_directories(gaMeshRenderContracts INTERFACE
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<INSTALL_INTERFACE:include>")
target_sources(gaMeshRenderContracts INTERFACE ${GA_MESH_RENDER_CONTRACT_HEADERS})
if(BUILD_TESTING)
    add_executable(gaMeshFrameTests ${GA_MESH_RENDER_CONTRACT_TEST_SOURCES})
    target_link_libraries(gaMeshFrameTests PRIVATE GeometryArtist::MeshRenderContracts)
    set_target_properties(gaMeshFrameTests PROPERTIES
        CXX_EXTENSIONS OFF AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    add_test(NAME gaMeshFrameTests COMMAND gaMeshFrameTests)
endif()
