set(GA_CUTTING_DEMO_HEADERS include/GACuttingDemoController.h include/GADemoRunReport.h include/GADemoReplay.h
    include/GALegacyPoseCsv.h include/IGADemoRun.h include/IGADemoReplayCodec.h include/GADemoReplayAssembly.h include/GADemoReplayWorkflow.h)
set(GA_CUTTING_DEMO_SOURCES src/GACuttingDemoController.cpp src/GADemoRunReport.cpp src/GADemoReplay.cpp
    src/GALegacyPoseCsv.cpp src/GADemoReplayAssembly.cpp src/GADemoReplayWorkflow.cpp src/GADemoReplayInput.h src/GADemoReplayInput.cpp)
set(GA_DEMO_REPLAY_TEST_SOURCES tests/GADemoReplayTests.cpp)
set(GA_DEMO_RUN_REPORT_TEST_SOURCES tests/GADemoRunReportTests.cpp)

set(GA_SPHERE_DEMO_HEADERS include/GASphereDemoRecipe.h include/GASphereDemoController.h)
set(GA_SPHERE_DEMO_SOURCES src/GASphereDemoRecipe.cpp src/GASphereDemoController.cpp)
set(GA_SPHERE_DEMO_TEST_SOURCES tests/GASphereDemoTests.cpp)

set(GA_BUNNY_DEMO_HEADERS include/GAMeshCarvingRecipe.h include/GABunnyDemoController.h)
set(GA_BUNNY_DEMO_SOURCES src/GAMeshCarvingRecipe.cpp src/GABunnyDemoController.cpp)
set(GA_BUNNY_DEMO_TEST_SOURCES tests/GABunnyDemoTests.cpp)

set(GA_RANDOM_DEMO_HEADERS include/GARandomDemoSettings.h include/GARandomDemoRecipe.h include/GARandomDemoController.h)
set(GA_RANDOM_DEMO_SOURCES src/GARandomDemoRecipe.cpp src/GARandomDemoController.cpp)
set(GA_RANDOM_DEMO_TEST_SOURCES tests/GARandomDemoTests.cpp)

set(GA_DEMO_REPLAY_WORKFLOW_TEST_SOURCES tests/GADemoReplayWorkflowTests.cpp)
set(GA_DEMO_PREPARATION_TEST_SOURCES tests/GADemoPreparationTests.cpp)

set(GA_DEMO_REPLAY_CLI_SOURCES src/GADemoReplayMain.cpp)
set(GA_DEMO_REPLAY_CLI_TEST_SCRIPT ${CMAKE_CURRENT_LIST_DIR}/tests/GADemoReplayCliTests.cmake)
