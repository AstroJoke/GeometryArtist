include("${CMAKE_CURRENT_SOURCE_DIR}/source.cmake")
find_package(CGAL 5.6 REQUIRED)
add_library(gaCgalSpatialMotion STATIC ${GA_CGAL_MOTION_HEADERS} ${GA_CGAL_MOTION_SOURCES})
add_library(GeometryArtist::CgalSpatialMotion ALIAS gaCgalSpatialMotion)
target_include_directories(gaCgalSpatialMotion PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../src" "${CMAKE_CURRENT_SOURCE_DIR}/../coordinates/src"
            "${CMAKE_CURRENT_SOURCE_DIR}/../spatial/src")
target_link_libraries(gaCgalSpatialMotion PUBLIC GeometryArtist::SpatialMotionContracts
    PRIVATE GeometryArtist::CgalCoordinates GeometryArtist::CgalSpatialGeometry CGAL::CGAL)
set_target_properties(gaCgalSpatialMotion PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
    POSITION_INDEPENDENT_CODE ON AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
if(MSVC)
    target_compile_options(gaCgalSpatialMotion PRIVATE /utf-8)
endif()
if(BUILD_TESTING)
    add_executable(gaCgalSpatialMotionTests ${GA_CGAL_MOTION_TEST_SOURCES})
    target_include_directories(gaCgalSpatialMotionTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../tests"
        "${CMAKE_CURRENT_SOURCE_DIR}/../spatial/src")
    target_link_libraries(gaCgalSpatialMotionTests PRIVATE GeometryArtist::CgalSpatialMotion GeometryArtist::CgalSpatialGeometry
        GeometryArtist::SpatialPoseSessionCore GeometryArtist::CoordinateCore)
    set_target_properties(gaCgalSpatialMotionTests PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
        AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    if(MSVC)
        target_compile_options(gaCgalSpatialMotionTests PRIVATE /utf-8)
    endif()
    add_test(NAME ga.geometry.cgal_spatial_motion COMMAND gaCgalSpatialMotionTests)
    set_tests_properties(ga.geometry.cgal_spatial_motion PROPERTIES TIMEOUT 120)
endif()
