#pragma once

#include "geometry_artist_main.h"

#ifdef GA_APP_MESH_IMPORT
#include "GAArtifactStore.h"
#include "GADataStore.h"
#include "GAFileIOService.h"
#include "GAFilePluginLoader.h"
class QListWidget;
#endif

#ifdef GA_APP_SPATIAL_PREVIEW
#include "GABunnyDemoController.h"
#include "GADemoReplayAssembly.h"
#include "GADemoReplayWorkflow.h"
#include "GAOrbitCamera.h"
#include "GAQtSpatialJogInput.h"
#include "GASpatialJogSession.h"
#include "GARandomDemoController.h"
#include "GAQtSpatialMeshExport.h"
#include "GASpatialPreviewSession.h"
#include "GASphereDemoController.h"
#include "GAMeshRepairSession.h"
#include "GAHelicalMeshSession.h"
#include <atomic>
class QLabel;
class QProgressBar;
class GAQtRhiRenderWindow;
#endif

class geomart::GeometryArtistMain::Impl
{
public:
#ifdef GA_APP_MESH_IMPORT
    // The file service releases borrowed codecs before their library unloads.
    GAFilePluginLoader loader;
    GADataStore data;
    GAArtifactStore artifacts;
    GAFileIOService files;
    GAImportUseCase importer{files, data, artifacts};
    QListWidget* importedMeshes = nullptr; // Qt owns the widget.
    QString filter;
    QString error;
    bool ready = false;
#endif
#ifdef GA_APP_SPATIAL_PREVIEW
    std::shared_ptr<std::atomic<bool>> closing = std::make_shared<std::atomic<bool>>(false);
    std::shared_ptr<std::atomic<bool>> posted = std::make_shared<std::atomic<bool>>(false);
    std::unique_ptr<GAMeshRepairSession> repair;
    std::unique_ptr<GAHelicalMeshSession> helical;
    std::unique_ptr<GAQtSpatialMeshExport> meshExport;
    std::unique_ptr<GASpatialPreviewSession> preview;
    std::unique_ptr<GASpatialJogSession> jog;
    std::unique_ptr<GAQtSpatialJogInput> jogInput;
    QAction* keyboardCut = nullptr;
    GADemoReplayAssembly replayAssembly;
    GADemoReplayWorkflow replayWorkflow{replayAssembly.policy<IGADemoReplayCodec>()};
    std::unique_ptr<GACuttingDemoController> replayDemo;
    std::unique_ptr<GARandomDemoController> randomDemo;
    std::unique_ptr<GABunnyDemoController> bunnyDemo;
    std::unique_ptr<GASphereDemoController> sphereDemo;
    // Controllers own their report for the lifetime of the window.
    const IGADemoRun* lastDemo = nullptr;
    void publishMesh(std::unique_ptr<GAMeshDataObject> mesh, const char* name, const QString& summary,
                     const QString& tooltip);
    QAction* showOperand = nullptr;
    QAction* restoreStock = nullptr;
    GASpatialWorkflowStep step = GASpatialWorkflowStep::MachinedStock;
    GAOrbitCamera camera, inputCamera;
    GAOrbitCamera& activeCamera() { return step == GASpatialWorkflowStep::MachinedStock ? camera : inputCamera; }
    std::weak_ptr<const ga::render::MeshGeometry> framedInput;
    QLabel* emptyStep = nullptr;
    QPointF dragPosition;
    Qt::MouseButton dragButton = Qt::NoButton;
    QAction* panTool = nullptr;
    bool panDrag = false;
    bool fitNextPublication = false;
    QProgressBar* poseProgress = nullptr;
    QWidget* viewport = nullptr;
    GAQtRhiRenderWindow* primaryWindow = nullptr;
#endif
};
