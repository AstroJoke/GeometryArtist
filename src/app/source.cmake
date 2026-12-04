set(APP_WINDOW_SOURCES
    src/geometry_artist_main.cpp
    src/GeometryArtistMainViewport.cpp
    src/GeometryArtistMainFiles.cpp
)
set(APP_HEADERS include/geometry_artist_main.h src/GeometryArtistMainPrivate.h)
set(APP_UI_FILES ui/main_window/geometry_artist_main.ui)
set(APP_IMPORT_TEST_SOURCES tests/GAAppImportTests.cpp)
if(TARGET gaQtRhiWindow)
    list(APPEND APP_WINDOW_SOURCES
        src/GAQtWorkflowSidebar.cpp
        src/GAQtSpatialJogInput.cpp
        src/GAQtDemoActions.cpp
        src/GeometryArtistMainSession.cpp
        src/GeometryArtistMainCutting.cpp
        src/GeometryArtistMainDemos.cpp
        src/GAQtPoseCutDialog.cpp src/GAQtSpatialMeshExport.cpp src/GAQtHelicalMeshDialog.cpp
        src/GAQtSpatialPlacementDialog.cpp src/GAQtMeshRepairDialog.cpp)
    list(APPEND APP_HEADERS
        src/GAQtWorkflowSidebar.h
        include/GAQtSpatialJogInput.h
        src/GAQtDemoActions.h
        include/GABunnyRunSettings.h include/GAPoseCutSettings.h include/GAQtPoseCutDialog.h
        include/GAQtSpatialMeshExport.h include/GAQtHelicalMeshDialog.h
        include/GAQtMeshRepairDialog.h include/GASpatialPlacementSettings.h include/GAQtSpatialPlacementDialog.h)
endif()
set(APP_SOURCES main.cpp ${APP_WINDOW_SOURCES})
