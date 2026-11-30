include("${CMAKE_CURRENT_SOURCE_DIR}/source.cmake")
find_package(CGAL 5.6 REQUIRED)
add_library(gaCgalSpatialGeometry STATIC ${GA_CGAL_SPATIAL_HEADERS} ${GA_CGAL_SPATIAL_PRIVATE_HEADERS} ${GA_CGAL_SPATIAL_SOURCES})
add_library(GeometryArtist::CgalSpatialGeometry ALIAS gaCgalSpatialGeometry)
target_include_directories(gaCgalSpatialGeometry PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../src")
target_link_libraries(gaCgalSpatialGeometry PUBLIC GeometryArtist::CgalGeometry GeometryArtist::SpatialGeometryContracts
    PRIVATE CGAL::CGAL GeometryArtist::SpatialSceneCore)
set_target_properties(gaCgalSpatialGeometry PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
    POSITION_INDEPENDENT_CODE ON AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
if(MSVC)
    target_compile_options(gaCgalSpatialGeometry PRIVATE /utf-8)
endif()
if(BUILD_TESTING)
    add_executable(gaCgalSpatialSessionTests ${GA_CGAL_SPATIAL_TEST_SOURCES})
    target_include_directories(gaCgalSpatialSessionTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../tests")
    target_link_libraries(gaCgalSpatialSessionTests PRIVATE GeometryArtist::CgalSpatialGeometry GeometryArtist::SpatialBooleanSessionCore)
    set_target_properties(gaCgalSpatialSessionTests PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
        AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    if(MSVC)
        target_compile_options(gaCgalSpatialSessionTests PRIVATE /utf-8)
    endif()
    add_test(NAME ga.geometry.cgal_spatial_session COMMAND gaCgalSpatialSessionTests)
    set_tests_properties(ga.geometry.cgal_spatial_session PROPERTIES TIMEOUT 120
        ENVIRONMENT "OMP_NUM_THREADS=2;OMP_DYNAMIC=FALSE;OMP_THREAD_LIMIT=2")
endif()
