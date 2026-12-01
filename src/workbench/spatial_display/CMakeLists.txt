include("${CMAKE_CURRENT_SOURCE_DIR}/source.cmake")
add_library(gaWorkbenchSpatialDisplay STATIC ${GA_SPATIAL_DISPLAY_HEADERS} ${GA_SPATIAL_DISPLAY_SOURCES})
add_library(GeometryArtist::WorkbenchSpatialDisplay ALIAS gaWorkbenchSpatialDisplay)
target_include_directories(gaWorkbenchSpatialDisplay PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(gaWorkbenchSpatialDisplay PUBLIC GeometryArtist::SpatialPoseSessionCore GeometryArtist::MeshRenderContracts
    PRIVATE GeometryArtist::DataCore GeometryArtist::OperationSessionCore)
set_target_properties(gaWorkbenchSpatialDisplay PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
    POSITION_INDEPENDENT_CODE ON AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
if(MSVC)
    target_compile_options(gaWorkbenchSpatialDisplay PRIVATE /utf-8)
endif()
if(BUILD_TESTING)
    add_executable(gaSpatialOperandDisplayTests ${GA_SPATIAL_OPERAND_DISPLAY_TESTS})
    target_link_libraries(gaSpatialOperandDisplayTests PRIVATE GeometryArtist::WorkbenchSpatialDisplay GeometryArtist::CoordinateCore)
    target_include_directories(gaSpatialOperandDisplayTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    set_target_properties(gaSpatialOperandDisplayTests PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
        AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    add_test(NAME ga.workbench.operand_display COMMAND gaSpatialOperandDisplayTests)
    set_tests_properties(ga.workbench.operand_display PROPERTIES TIMEOUT 30)

    add_executable(gaSpatialDisplayBridgeTests ${GA_SPATIAL_DISPLAY_TEST_SOURCES})
    target_link_libraries(gaSpatialDisplayBridgeTests PRIVATE GeometryArtist::WorkbenchSpatialDisplay)
    set_target_properties(gaSpatialDisplayBridgeTests PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
        AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    if(MSVC)
        target_compile_options(gaSpatialDisplayBridgeTests PRIVATE /utf-8)
    endif()
    add_test(NAME ga.workbench.spatial_display COMMAND gaSpatialDisplayBridgeTests)
    set_tests_properties(ga.workbench.spatial_display PROPERTIES TIMEOUT 30)

    add_executable(gaSpatialDisplaySchedulerTests ${GA_SPATIAL_DISPLAY_SCHEDULER_TEST_SOURCES})
    target_link_libraries(gaSpatialDisplaySchedulerTests PRIVATE GeometryArtist::WorkbenchSpatialDisplay)
    set_target_properties(gaSpatialDisplaySchedulerTests PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
        AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    if(MSVC)
        target_compile_options(gaSpatialDisplaySchedulerTests PRIVATE /utf-8)
    endif()
    add_test(NAME ga.workbench.spatial_display_scheduler COMMAND gaSpatialDisplaySchedulerTests)
    set_tests_properties(ga.workbench.spatial_display_scheduler PROPERTIES TIMEOUT 30)

    add_executable(gaSpatialPoseReportTests ${GA_SPATIAL_POSE_REPORT_TEST_SOURCES})
    target_link_libraries(gaSpatialPoseReportTests PRIVATE GeometryArtist::WorkbenchSpatialDisplay)
    set_target_properties(gaSpatialPoseReportTests PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF
        AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    if(MSVC)
        target_compile_options(gaSpatialPoseReportTests PRIVATE /utf-8)
    endif()
    add_test(NAME ga.workbench.pose_report COMMAND gaSpatialPoseReportTests)
endif()
