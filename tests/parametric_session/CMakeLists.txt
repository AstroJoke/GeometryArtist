include("${CMAKE_CURRENT_SOURCE_DIR}/source.cmake")
add_executable(gaCgalHelicalSessionTests ${GA_CGAL_HELICAL_TESTS})
target_link_libraries(gaCgalHelicalSessionTests PRIVATE GeometryArtist::WorkbenchParametric
    GeometryArtist::CgalSpatialGeometry GeometryArtist::WorkbenchSpatialDisplay)
target_include_directories(gaCgalHelicalSessionTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../src/adapters/geometry/cgal/tests")
set_target_properties(gaCgalHelicalSessionTests PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
    AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME ga.workbench.cgal_helical COMMAND gaCgalHelicalSessionTests)
set_tests_properties(ga.workbench.cgal_helical PROPERTIES TIMEOUT 120)
