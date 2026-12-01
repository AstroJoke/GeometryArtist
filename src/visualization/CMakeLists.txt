include("${CMAKE_CURRENT_SOURCE_DIR}/source.cmake")

add_library(gaVisualizationContracts INTERFACE)
add_library(GeometryArtist::VisualizationContracts ALIAS gaVisualizationContracts)
target_compile_features(gaVisualizationContracts INTERFACE cxx_std_20)
target_include_directories(gaVisualizationContracts INTERFACE "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>")
target_sources(gaVisualizationContracts INTERFACE ${GA_VIEW_HEADERS})

add_library(gaVisualizationCore STATIC ${GA_CAMERA_HEADERS} ${GA_CAMERA_SOURCES})
add_library(GeometryArtist::VisualizationCore ALIAS gaVisualizationCore)
target_link_libraries(gaVisualizationCore PUBLIC GeometryArtist::VisualizationContracts)
target_include_directories(gaVisualizationCore PUBLIC "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/camera/include>")
set_target_properties(gaVisualizationCore PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_EXTENSIONS OFF
    AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

if(BUILD_TESTING)
    add_executable(gaOrbitCameraTests ${GA_CAMERA_TEST_SOURCES})
    target_link_libraries(gaOrbitCameraTests PRIVATE GeometryArtist::VisualizationCore)
    set_target_properties(gaOrbitCameraTests PROPERTIES CXX_EXTENSIONS OFF AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    add_test(NAME ga.visualization.orbit_camera COMMAND gaOrbitCameraTests)
endif()
