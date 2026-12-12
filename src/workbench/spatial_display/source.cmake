set(GA_SPATIAL_DISPLAY_HEADERS ${CMAKE_CURRENT_LIST_DIR}/include/GASpatialDisplayBridge.h
    ${CMAKE_CURRENT_LIST_DIR}/include/GASpatialDisplayScheduler.h
    ${CMAKE_CURRENT_LIST_DIR}/include/GASpatialPreviewSession.h
    ${CMAKE_CURRENT_LIST_DIR}/include/GASpatialPoseDiagnostics.h
    ${CMAKE_CURRENT_LIST_DIR}/include/GASpatialSolidExportPreparation.h
    ${CMAKE_CURRENT_LIST_DIR}/include/GASpatialMeshSnapshot.h)
set(GA_SPATIAL_DISPLAY_SOURCES ${CMAKE_CURRENT_LIST_DIR}/src/GASpatialDisplayBridge.cpp
    ${CMAKE_CURRENT_LIST_DIR}/src/GASpatialDisplayScheduler.cpp
    ${CMAKE_CURRENT_LIST_DIR}/src/GASpatialPreviewSession.cpp
    ${CMAKE_CURRENT_LIST_DIR}/src/GASpatialPoseDiagnostics.cpp
    ${CMAKE_CURRENT_LIST_DIR}/src/GASpatialSolidExportPreparation.cpp
    ${CMAKE_CURRENT_LIST_DIR}/src/GASpatialMeshSnapshot.cpp)
set(GA_SPATIAL_DISPLAY_TEST_SOURCES ${CMAKE_CURRENT_LIST_DIR}/tests/GASpatialDisplayBridgeTests.cpp)
set(GA_SPATIAL_DISPLAY_SCHEDULER_TEST_SOURCES ${CMAKE_CURRENT_LIST_DIR}/tests/GASpatialDisplaySchedulerTests.cpp)

list(APPEND GA_SPATIAL_DISPLAY_HEADERS ${CMAKE_CURRENT_LIST_DIR}/include/GASpatialPoseReportWriter.h)
list(APPEND GA_SPATIAL_DISPLAY_SOURCES ${CMAKE_CURRENT_LIST_DIR}/src/GASpatialPoseReportWriter.cpp)
set(GA_SPATIAL_POSE_REPORT_TEST_SOURCES ${CMAKE_CURRENT_LIST_DIR}/tests/GASpatialPoseReportTests.cpp)

list(APPEND GA_SPATIAL_DISPLAY_HEADERS ${CMAKE_CURRENT_LIST_DIR}/include/GASpatialOperandDisplay.h
    ${CMAKE_CURRENT_LIST_DIR}/include/GASpatialOperandSnapshot.h
    ${CMAKE_CURRENT_LIST_DIR}/src/GASpatialMeshProjection.h)
list(APPEND GA_SPATIAL_DISPLAY_SOURCES ${CMAKE_CURRENT_LIST_DIR}/src/GASpatialOperandDisplay.cpp
    ${CMAKE_CURRENT_LIST_DIR}/src/GASpatialOperandSnapshot.cpp
    ${CMAKE_CURRENT_LIST_DIR}/src/GASpatialMeshProjection.cpp)
set(GA_SPATIAL_OPERAND_DISPLAY_TESTS ${CMAKE_CURRENT_LIST_DIR}/tests/GASpatialOperandDisplayTests.cpp)

list(APPEND GA_SPATIAL_DISPLAY_HEADERS ${CMAKE_CURRENT_LIST_DIR}/include/GASpatialJogSession.h)
list(APPEND GA_SPATIAL_DISPLAY_SOURCES ${CMAKE_CURRENT_LIST_DIR}/src/GASpatialJogSession.cpp)
