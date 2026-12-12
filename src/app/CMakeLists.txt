cmake_minimum_required(VERSION 3.20)

project(GeometryArtist_Main)

include(${CMAKE_CURRENT_SOURCE_DIR}/source.cmake)

add_executable(${PROJECT_NAME}
    ${APP_SOURCES}
    ${APP_HEADERS}
    ${APP_UI_FILES}
    # *.qrc files can be added here if any
)

message("=== UI Configuration ===")
message(STATUS "CMAKE_AUTOUIC: ${CMAKE_AUTOUIC}")
message(STATUS "UI Files found: ${APP_UI_FILES}")

target_link_libraries(${PROJECT_NAME}
    PRIVATE
        Qt6::Core
        Qt6::Widgets
        Qt6::Xml
        Qt6::Gui
        Qt6::PrintSupport
        Qt6::OpenGL
        Qt6::OpenGLWidgets
)

target_include_directories(${PROJECT_NAME}
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${CMAKE_CURRENT_BINARY_DIR}"
        "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}_autogen/include_$<CONFIG>"
)

set_target_properties(${PROJECT_NAME} PROPERTIES
    DEBUG_POSTFIX "_d"
    AUTOUIC_SEARCH_PATHS "${CMAKE_CURRENT_SOURCE_DIR}/ui"
)

target_compile_definitions(${PROJECT_NAME}
    PRIVATE
        $<$<CONFIG:Debug>:ENABLE_OPENGL_DEBUG=1>
        $<$<NOT:$<CONFIG:Debug>>:ENABLE_OPENGL_DEBUG=0>
)

if(CMAKE_GENERATOR MATCHES "Visual Studio")

    source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}"
        PREFIX "Source Files"
        FILES ${APP_SOURCES}
    )
    source_group("Header Files" FILES ${APP_HEADERS})
    source_group("Form Files" FILES ${APP_UI_FILES})

    source_group("Generated Files" REGULAR_EXPRESSION ".*autogen.*")
    source_group("Generated Files\\moc" REGULAR_EXPRESSION ".*[\\/]+moc_.*\\.(cpp|cxx)$")
    source_group("Generated Files\\ui" REGULAR_EXPRESSION ".*[\\/]+ui_.*\\.(h|hpp)$")
    source_group("Generated Files\\qrc" REGULAR_EXPRESSION ".*[\\/]+qrc_.*\\.(cpp|cxx)$")

endif()

if(TARGET gaWorkbenchRuntime AND TARGET gaFileIO)
    if(TARGET gaQtRhiWindow)
        set(bunnyMesh "${CMAKE_CURRENT_SOURCE_DIR}/../../assets/bunny/stanford_bunny_sealed.off")
        set(bunnyDirectory "$<TARGET_FILE_DIR:GeometryArtist_Main>/resources/bunny")
        add_custom_target(gaBunnyWindowResource
            COMMAND ${CMAKE_COMMAND} -E make_directory "${bunnyDirectory}"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "${bunnyMesh}" "${bunnyDirectory}"
            DEPENDS "${bunnyMesh}"
            VERBATIM)
    endif()
    if(BUILD_TESTING)
        add_executable(gaAppImportTests ${APP_IMPORT_TEST_SOURCES} ${APP_WINDOW_SOURCES} ${APP_HEADERS} ${APP_UI_FILES})
        target_include_directories(gaAppImportTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
        target_link_libraries(gaAppImportTests PRIVATE Qt6::Widgets)
        set_target_properties(gaAppImportTests PROPERTIES AUTOUIC_SEARCH_PATHS "${CMAKE_CURRENT_SOURCE_DIR}/ui")
        if(TARGET gaFileMeshCodecs)
            add_test(NAME ga.app.import COMMAND gaAppImportTests $<TARGET_FILE:gaFileMeshCodecs>)
        else()
            add_test(NAME ga.app.import COMMAND gaAppImportTests)
        endif()
        if(TARGET gaQtRhiWindow)
            target_include_directories(gaAppImportTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../adapters/geometry/cgal/tests")
            if(TARGET gaFileMeshCodecs)
                target_compile_definitions(gaAppImportTests PRIVATE GA_TEST_CAPTURE_PREVIEW)
                add_test(NAME ga.app.legacy_static_csv COMMAND gaAppImportTests $<TARGET_FILE:gaFileMeshCodecs> --legacy-static-csv)
                set_tests_properties(ga.app.legacy_static_csv PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
                add_test(NAME ga.app.keyboard_jog COMMAND gaAppImportTests $<TARGET_FILE:gaFileMeshCodecs> --keyboard-jog)
                set_tests_properties(ga.app.keyboard_jog PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
                add_test(NAME ga.app.workflow_steps COMMAND gaAppImportTests --workflow-steps)
                set_tests_properties(ga.app.workflow_steps PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
            endif()
            add_test(NAME ga.app.demo_report_export COMMAND gaAppImportTests --demo-report)
            set_tests_properties(ga.app.demo_report_export PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
            add_test(NAME ga.app.random_window COMMAND gaAppImportTests --random-window)
            set_tests_properties(ga.app.random_window PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
            add_test(NAME ga.app.random_replay_file COMMAND gaAppImportTests --random-replay-file)
            set_tests_properties(ga.app.random_replay_file PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
            add_test(NAME ga.app.bunny_window COMMAND gaAppImportTests --bunny-window)
            set_tests_properties(ga.app.bunny_window PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 180)
            add_test(NAME ga.app.sphere_window COMMAND gaAppImportTests --sphere-window)
            set_tests_properties(ga.app.sphere_window PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 180)
        endif()
        set_tests_properties(ga.app.import PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
    endif()
    foreach(appTarget IN ITEMS GeometryArtist_Main gaAppImportTests)
        if(TARGET ${appTarget})
            if(MSVC)
                target_compile_options(${appTarget} PRIVATE /utf-8)
            endif()
            target_compile_definitions(${appTarget} PRIVATE GA_APP_MESH_IMPORT)
            target_link_libraries(${appTarget} PRIVATE GeometryArtist::WorkbenchRuntime GeometryArtist::FileIO)
            if(TARGET gaFileMeshCodecs)
                add_dependencies(${appTarget} gaFileMeshCodecs)
                target_compile_definitions(${appTarget} PRIVATE GA_FILE_PLUGIN_NAME="$<TARGET_FILE_NAME:gaFileMeshCodecs>")
            endif()
            if(TARGET gaQtRhiWindow)
                target_compile_definitions(${appTarget} PRIVATE GA_APP_SPATIAL_PREVIEW)
                add_dependencies(${appTarget} gaBunnyWindowResource)
                target_link_libraries(${appTarget} PRIVATE gaRandomDemo gaBunnyDemo gaSphereDemo GeometryArtist::WorkbenchParametric GeometryArtist::WorkbenchSpatialDisplay
                    GeometryArtist::CgalSpatialMotion GeometryArtist::CgalSpatialGeometry GeometryArtist::CgalMeshRepair GeometryArtist::WorkbenchMeshRepair
                    GeometryArtist::QtRhiWindowRender GeometryArtist::VisualizationCore)
            endif()
        endif()
    endforeach()
endif()
