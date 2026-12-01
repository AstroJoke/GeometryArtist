include("${CMAKE_CURRENT_SOURCE_DIR}/source.cmake")
add_library(gaWorkbenchParametric STATIC ${GA_HELICAL_SESSION_HEADERS} ${GA_HELICAL_SESSION_SOURCES})
add_library(GeometryArtist::WorkbenchParametric ALIAS gaWorkbenchParametric)
target_include_directories(gaWorkbenchParametric PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(gaWorkbenchParametric PUBLIC GeometryArtist::ParametricMeshContracts
    GeometryArtist::SpatialGeometryContracts GeometryArtist::OperationSessionCore
    PRIVATE GeometryArtist::ParametricMeshCore)
set_target_properties(gaWorkbenchParametric PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
    POSITION_INDEPENDENT_CODE ON AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
if(MSVC)
    target_compile_options(gaWorkbenchParametric PRIVATE /utf-8)
endif()
if(BUILD_TESTING)
    add_executable(gaHelicalMeshSessionTests ${GA_HELICAL_SESSION_TESTS})
    target_link_libraries(gaHelicalMeshSessionTests PRIVATE GeometryArtist::WorkbenchParametric)
    set_target_properties(gaHelicalMeshSessionTests PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
        AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    add_test(NAME ga.workbench.helical_session COMMAND gaHelicalMeshSessionTests)
    set_tests_properties(ga.workbench.helical_session PROPERTIES TIMEOUT 30)
endif()
