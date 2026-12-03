#include "geometry_artist_main.h"
#include "main_window/ui_geometry_artist_main.h"

#ifdef GA_APP_MESH_IMPORT
#include "GAArtifactStore.h"
#include "GADataStore.h"
#include "GAFileCodec.h"
#include "GAFileIOService.h"
#include "GAFilePluginLoader.h"
#include "GAMeshDataObject.h"

#endif

#ifdef GA_APP_SPATIAL_PREVIEW
#include "GABunnyDemoController.h"
#include "GADemoReplayAssembly.h"
#include "GADemoReplayWorkflow.h"
#include "GACgalMeshInputRepairer.h"
#include "GAQtMeshRepairDialog.h"
#include "GAMeshRepairSession.h"
#include "GACgalSpatialGeometryAdapter.h"
#include "GACgalSpatialMotionAdapter.h"
#include "GAOrbitCamera.h"
#include "GARandomDemoController.h"
#include "GAQtPoseCutDialog.h"
#include "GAQtSpatialMeshExport.h"
#include "GAQtHelicalMeshDialog.h"
#include "GAQtSpatialPlacementDialog.h"
#include <QScopeGuard>
#include "GAQtRhiMeshWidget.h"
#include "GASpatialPreviewSession.h"
#include "GASphereDemoController.h"
#include "GASpatialPoseReportWriter.h"
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QSpinBox>
#include <QSaveFile>
#include <QSplitter>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <QInputDialog>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QProgressBar>
#include <QWheelEvent>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#endif

#include <QActionGroup>
#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QKeySequence>
#include <QLabel>
#include <QListWidget>
#include <QMenuBar>
#include <QMessageBox>
#include <QStatusBar>
#include <QStringList>
#include <QVariant>

#include <exception>

#ifdef GA_APP_MESH_IMPORT
namespace
{
QString defaultFilePlugin()
{
#ifdef GA_FILE_PLUGIN_NAME
    const QDir executable(QCoreApplication::applicationDirPath());
    const QString name = QString::fromUtf8(GA_FILE_PLUGIN_NAME);
    // Exact configured filename only, never scan arbitrary libraries. Search a
    // packaged layout, then single-config and Xcode/VS multi-config build layouts.
    const QStringList candidates{
        executable.filePath("plugins/file/" + name),
        executable.filePath("../plugins/file/" + name),
        executable.filePath("../../plugins/file/" + executable.dirName() + "/" + name)};
    for (const auto& candidate : candidates)
    {
        if (QFileInfo::exists(candidate))
        {
            return QDir::cleanPath(candidate);
        }
    }
#endif
    return {};
}

class ImportCursor
{
public:
    ImportCursor()
    {
        QApplication::setOverrideCursor(Qt::WaitCursor);
    }
    ~ImportCursor()
    {
        QApplication::restoreOverrideCursor();
    }
};
} // namespace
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
    GADemoReplayAssembly replayAssembly;
    GADemoReplayWorkflow replayWorkflow{replayAssembly.policy<IGADemoReplayCodec>()};
    std::unique_ptr<GACuttingDemoController> replayDemo;
    std::unique_ptr<GARandomDemoController> randomDemo;
    std::unique_ptr<GABunnyDemoController> bunnyDemo;
    std::unique_ptr<GASphereDemoController> sphereDemo;
    // Controllers own their report for the lifetime of the window.
    const IGADemoRun* lastDemo = nullptr;
    void publishMesh(std::unique_ptr<GAMeshDataObject> mesh, const char* name, const QString& summary,
                     const QString& tooltip)
    {
        auto item = std::make_unique<QListWidgetItem>(summary);
        item->setToolTip(tooltip);
        const auto handle = data.registe(std::move(mesh));
        auto releaseData = qScopeGuard([&] { (void)data.release(handle); });
        const auto artifact = artifacts.create(GAArtifactType::Mesh, name, "application/x-geometry-artist-data", handle);
        if (artifact == GAInvalidArtifactId)
            throw std::runtime_error("Cannot publish mesh artifact");
        auto removeArtifact = qScopeGuard([&] { (void)artifacts.remove(artifact); });
        item->setData(Qt::UserRole, QVariant::fromValue(static_cast<qulonglong>(artifact)));
        importedMeshes->addItem(item.get());
        auto* published = item.release();
        removeArtifact.dismiss();
        releaseData.dismiss();
        importedMeshes->setCurrentItem(published);
    }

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
    ga::render::RhiMeshWidget* viewport = nullptr;
#endif
};

geomart::GeometryArtistMain::GeometryArtistMain(QWidget* parent, Qt::WindowFlags flags)
    : QMainWindow(parent, flags)
    , impl_(std::make_unique<Impl>())
{
    ui_ = new Ui_Geometry_artist_mainwindow();
#ifdef GA_APP_SPATIAL_PREVIEW
    // Install the RHI child before the native menu bar can create the window surface.
    impl_->viewport = new ga::render::RhiMeshWidget(this);
#endif
    ui_->setupUi(this);
    treatGUI();
    treatMenu();
    treatAction();
#ifdef GA_APP_MESH_IMPORT
    (void)initializeFileImport(defaultFilePlugin());
#endif
}

geomart::GeometryArtistMain::~GeometryArtistMain()
{
#ifdef GA_APP_SPATIAL_PREVIEW
    impl_->closing->store(true);
    impl_->repair.reset();
    impl_->helical.reset();
    impl_->meshExport.reset(); // Join before the file service shuts down.
    impl_->replayDemo.reset();
    impl_->randomDemo.reset();
    impl_->bunnyDemo.reset();
    impl_->sphereDemo.reset();
    impl_->replayAssembly.shutdown();
    impl_->preview.reset(); // Join workers while the queued-event receiver is still alive.
#endif
#ifdef GA_APP_MESH_IMPORT
    impl_->files.shutdown();
#endif
    impl_.reset();
    delete ui_;
}

void geomart::GeometryArtistMain::treatGUI()
{
#ifdef GA_APP_MESH_IMPORT
    impl_->importedMeshes = new QListWidget(this);
    impl_->importedMeshes->setObjectName("importedMeshList");
#ifndef GA_APP_SPATIAL_PREVIEW
    auto* note =
        new QLabel(tr("Imported meshes are stored in the workbench. Spatial preview is disabled in this build."), this);
    note->setWordWrap(true);
    ui_->verticalLayout->addWidget(note);
    ui_->verticalLayout->addWidget(impl_->importedMeshes);
#endif
#endif
#ifdef GA_APP_SPATIAL_PREVIEW
    constexpr int SidebarWidth = 192;
    constexpr int ViewportMinimumHeight = 280;
    auto* workspace = new QSplitter(Qt::Horizontal, this);
    workspace->setObjectName("spatialWorkspace");
    workspace->setChildrenCollapsible(false);
    auto* sidebar = new QWidget(workspace);
    auto* panel = new QVBoxLayout(sidebar);
    panel->addWidget(new QLabel(tr("Workflow"), sidebar));
    auto* stepList = new QWidget(sidebar);
    auto* rows = new QVBoxLayout(stepList);
    rows->setContentsMargins(0, 0, 0, 0);
    constexpr int StepSpacing = 2;
    rows->setSpacing(StepSpacing);
    stepList->setStyleSheet(QStringLiteral(
        "QToolButton { background: transparent; border: 0; border-left: 2px solid transparent; padding: 3px 8px; }"
        "QToolButton:hover { background: palette(alternate-base); }"
        "QToolButton:checked { background: #3d3129; color: #ffb17a; border-left-color: #ff9c56; }"
        "QToolButton:focus { outline: 1px dotted palette(text); }"));
    panel->addWidget(stepList);
    auto* steps = new QButtonGroup(stepList);
    const auto addStep = [&](GASpatialWorkflowStep step, const QString& label, const char* name)
    {
        auto* button = new QToolButton(stepList);
        button->setObjectName(name);
        button->setText(label);
        button->setCheckable(true);
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        steps->addButton(button);
        button->setChecked(step == impl_->step);
        rows->addWidget(button);
        connect(button, &QToolButton::clicked, this, [this, step]
        {
            if (impl_->step == step)
                return;
            impl_->step = step;
            impl_->framedInput.reset();
            refreshSpatialFrame();
        });
    };
    addStep(GASpatialWorkflowStep::Stock, tr("Stock"), "workflowStock");
    addStep(GASpatialWorkflowStep::Cutter, tr("Cutter"), "workflowCutter");
    addStep(GASpatialWorkflowStep::Toolpath, tr("Toolpath"), "workflowToolpath");
    addStep(GASpatialWorkflowStep::MachinedStock, tr("Machined Stock"), "workflowMachinedStock");
    panel->addWidget(new QLabel(tr("Input Meshes"), sidebar));
    panel->addWidget(impl_->importedMeshes, 1);
    auto* previewStock = new QToolButton(sidebar);
    previewStock->setDefaultAction(ui_->actionChangeTarget);
    panel->addWidget(previewStock);
    workspace->addWidget(sidebar);
    workspace->addWidget(impl_->viewport);
    workspace->setStretchFactor(0, 0);
    workspace->setStretchFactor(1, 1);
    workspace->setSizes({SidebarWidth, width() - SidebarWidth});
    ui_->verticalLayout_2->setContentsMargins(0, 0, 0, 0);
    ui_->verticalLayout->addWidget(workspace);
    impl_->viewport->setObjectName("spatialPreviewViewport");
    impl_->viewport->setMinimumHeight(ViewportMinimumHeight);
    impl_->emptyStep = new QLabel(impl_->viewport);
    impl_->emptyStep->setObjectName("workflowEmptyState");
    impl_->emptyStep->setAttribute(Qt::WA_TransparentForMouseEvents);
    impl_->emptyStep->move(12, 10);
    impl_->emptyStep->hide();
    impl_->viewport->setFocusPolicy(Qt::StrongFocus);
    impl_->viewport->installEventFilter(this);
    impl_->viewport->setToolTip(tr("Drag with the selected camera tool. Shift-drag or middle-drag to pan, scroll to zoom, F to fit."));
    ga::render::MeshBatchPolicy batching;
    batching.enabled = true;
    impl_->viewport->setBatchPolicy(batching);
    const auto closing = impl_->closing, posted = impl_->posted;
    // Workers only post events; flags and receiver outlive join, with no worker reads of GUI/Impl state.
    auto wakeup = [this, closing, posted]
    {
        if (closing->load() || posted->exchange(true))
            return;
        QMetaObject::invokeMethod(
            this,
            [this, closing, posted]
            {
                posted->store(false);
                if (!closing->load())
                    pumpSpatialPreview();
            },
            Qt::QueuedConnection);
    };
    auto geometry = std::make_shared<GACgalSpatialGeometryAdapter>();
    auto motion = std::make_shared<GACgalSpatialMotionAdapter>();
    impl_->preview = std::make_unique<GASpatialPreviewSession>(
        geometry, GASpatialSessionPolicy{}, wakeup, motion, GASpatialPreviewDisplayPolicy{.prepareOperand = true, .prepareWorkflowViews = true});
    if (!impl_->replayAssembly.init())
        throw std::runtime_error("Cannot initialize the demo replay assembly");
    impl_->repair = std::make_unique<GAMeshRepairSession>(std::make_shared<GACgalMeshInputRepairer>(), wakeup);
    impl_->helical = std::make_unique<GAHelicalMeshSession>(std::make_shared<GACgalSpatialGeometryAdapter>(), wakeup);
    impl_->meshExport = std::make_unique<GAQtSpatialMeshExport>(impl_->files, wakeup, motion, geometry);
    impl_->replayDemo = std::make_unique<GACuttingDemoController>(*impl_->preview, wakeup);
    impl_->bunnyDemo = std::make_unique<GABunnyDemoController>(*impl_->preview, wakeup);
    impl_->randomDemo = std::make_unique<GARandomDemoController>(*impl_->preview, std::move(wakeup));
    impl_->sphereDemo = std::make_unique<GASphereDemoController>(*impl_->preview);
    impl_->poseProgress = new QProgressBar(this);
    impl_->poseProgress->setObjectName("poseCutProgress");
    impl_->poseProgress->hide();
    statusBar()->addPermanentWidget(impl_->poseProgress);
    refreshSpatialFrame();
#endif
}

void geomart::GeometryArtistMain::treatMenu()
{
    ui_->menubar->setStyleSheet(QStringLiteral(
        "QMenuBar { background: palette(window); border: 0; padding: 0 3px; spacing: 1px; }"
        "QMenuBar::item { background: transparent; padding: 3px 7px; border-radius: 3px; }"
        "QMenuBar::item:selected { background: palette(midlight); color: palette(window-text); }"));
#ifdef GA_APP_MESH_IMPORT
    ui_->actionopen_file->setText(tr("&Open Mesh..."));
    ui_->actionopen_file->setShortcut(QKeySequence::Open);
    connect(ui_->actionopen_file, &QAction::triggered, this, &GeometryArtistMain::openFile);
#else
    ui_->actionopen_file->setEnabled(false);
#endif
}

void geomart::GeometryArtistMain::treatAction()
{
    actgrpShading_ = new QActionGroup(this);
    actgrpShading_->addAction(ui_->actionFlatShading);
    actgrpShading_->addAction(ui_->actionGouraudShading);
#ifdef GA_APP_SPATIAL_PREVIEW
    ui_->actionFlatShading->setChecked(true);
    ui_->actionGouraudShading->setEnabled(false); // Only flat normals are supplied by the solid display bridge.
    ui_->actionChangeTarget->setText(tr("Preview selected solid"));
    ui_->actionDoboolean->setText(tr("Subtract selected mesh from preview"));
    ui_->actionReset->setText(tr("Stop current operation"));
    ui_->actionSubdivideMesh->setText(tr("Subdivide preview to depth..."));
    impl_->showOperand = new QAction(tr("Show operand wireframe"), this);
    impl_->showOperand->setObjectName("actionShowSpatialOperand");
    impl_->showOperand->setCheckable(true);
    impl_->showOperand->setChecked(true);
    impl_->showOperand->setToolTip(
        tr("Show the operand at its current placement or the endpoint of the last published cut."));
    ui_->menuView->addAction(impl_->showOperand);
    connect(impl_->showOperand, &QAction::toggled, this,
            [this]
            {
                refreshSpatialFrame();
            });
    impl_->restoreStock = new QAction(tr("Restore initial stock"), this);
    impl_->restoreStock->setObjectName("actionRestoreInitialStock");
    impl_->restoreStock->setToolTip(tr("Restore the original stock as one uncut body at its current pose."));
    impl_->restoreStock->setEnabled(false);
    ui_->menuEdit->addAction(impl_->restoreStock);
    connect(impl_->restoreStock, &QAction::triggered, this,
            [this]
            {
                (void)restoreInitialStock();
            });
    connect(ui_->menuEdit, &QMenu::aboutToShow, this, [this]
    {
        impl_->restoreStock->setEnabled(canRestoreInitialStock());
    });
    auto* merge = new QAction(tr("Merge current partitions"), this);
    merge->setObjectName("actionMergeSpatialPartitions");
    merge->setToolTip(tr("Compute an exact union in the background, replacing partitions with one body on success."));
    ui_->menuEdit->addAction(merge);
    connect(merge, &QAction::triggered, this,
            [this]
            {
                (void)mergeSpatialPartitions();
            });
    auto* stockPlacement = new QAction(tr("Set stock placement..."), this);
    stockPlacement->setObjectName("actionSetStockPlacement");
    ui_->menuEdit->addAction(stockPlacement);
    connect(stockPlacement, &QAction::triggered, this,
            [this]
            {
                if (spatialPreviewPending())
                    return;
                if (const auto settings = gaRequestSpatialPlacement(this, true))
                    (void)setStockPlacement(*settings);
            });
    const auto addPlacement = [this](const QString& title, const char* name, bool reuse)
    {
        auto* action = new QAction(title, this);
        action->setObjectName(name);
        ui_->menuEdit->addAction(action);
        connect(action, &QAction::triggered, this,
                [this, reuse]
                {
                    if (spatialPreviewPending())
                        return;
                    if (const auto settings = gaRequestSpatialPlacement(this))
                        (void)placeSelectedOperand(*settings, reuse);
                });
    };
    addPlacement(tr("Position selected operand (no cutting)..."), "actionPositionSelectedOperand", false);
    addPlacement(tr("Reposition current operand (no cutting)..."), "actionRepositionOperand", true);
    auto* subtractPositioned = new QAction(tr("Subtract positioned operand once"), this);
    subtractPositioned->setObjectName("actionSubtractPositionedOperand");
    ui_->menuEdit->addAction(subtractPositioned);
    connect(subtractPositioned, &QAction::triggered, this,
            [this]
            {
                (void)subtractPositionedOperand();
            });
    auto* repair = new QAction(tr("Repair selected mesh..."), this);
    repair->setObjectName("actionRepairSelectedMesh");
    ui_->menuEdit->addAction(repair);
    connect(repair, &QAction::triggered, this,
            [this]
            {
                if (spatialPreviewPending() || !impl_->importedMeshes->currentItem())
                    return;
                if (const auto options = gaRequestMeshRepair(this, false))
                    (void)repairSelectedMesh(*options);
            });
    auto* helix = new QAction(tr("Generate helical mesh..."), this);
    helix->setObjectName("actionGenerateHelicalMesh");
    ui_->menuEdit->addAction(helix);
    connect(helix, &QAction::triggered, this,
            [this]
            {
                if (spatialPreviewPending())
                    return;
                if (const auto request = gaRequestHelicalMesh(this))
                    (void)generateHelicalMesh(*request);
            });
    const auto addStockExport = [this](const QString& title, const char* name, bool unite)
    {
        auto* action = new QAction(title, this);
        action->setObjectName(name);
        ui_->menuFile->addAction(action);
        connect(action, &QAction::triggered, this, [this, title, unite]
        {
            if (!impl_->ready || spatialPreviewPending())
                return;
            QFileDialog dialog(this, title);
            dialog.setAcceptMode(QFileDialog::AcceptSave);
            dialog.setNameFilter(tr("OFF mesh (*.off)"));
            dialog.setDefaultSuffix("off");
            if (dialog.exec() == QDialog::Accepted && !dialog.selectedFiles().isEmpty())
                (void)exportSpatialMesh(dialog.selectedFiles().front(), unite);
        });
    };
    addStockExport(tr("Export partition meshes (internal faces retained)..."), "actionExportSpatialMesh", false);
    addStockExport(tr("Export unified result mesh..."), "actionExportSpatialUnion", true);
    auto* exportRepaired = new QAction(tr("Export repaired unified mesh..."), this);
    exportRepaired->setObjectName("actionExportRepairedSpatialMesh");
    ui_->menuFile->addAction(exportRepaired);
    connect(exportRepaired, &QAction::triggered, this,
            [this]
            {
                if (!impl_->ready || spatialPreviewPending())
                    return;
                const auto options = gaRequestMeshRepair(this);
                if (!options)
                    return;
                QFileDialog dialog(this, tr("Export repaired unified mesh"));
                dialog.setAcceptMode(QFileDialog::AcceptSave);
                dialog.setNameFilter(tr("OFF mesh (*.off)"));
                dialog.setDefaultSuffix("off");
                if (dialog.exec() == QDialog::Accepted && !dialog.selectedFiles().isEmpty())
                    (void)exportRepairedSpatialMesh(dialog.selectedFiles().front(), *options);
            });
    const auto addOperandExport = [this](const QString& title, const char* name, bool positioned)
    {
        auto* action = new QAction(title, this);
        action->setObjectName(name);
        ui_->menuFile->addAction(action);
        connect(action, &QAction::triggered, this, [this, title, positioned]
        {
            if (!impl_->ready || spatialPreviewPending())
                return;
            const auto snapshot = positioned ? impl_->preview->capturePositionedOperand() : impl_->preview->captureOperand();
            if (!snapshot)
            {
                statusBar()->showMessage(positioned ? tr("No positioned operand is available.")
                                                    : tr("No cutting step has been published."));
                return;
            }
            QFileDialog dialog(this, title);
            dialog.setAcceptMode(QFileDialog::AcceptSave);
            dialog.setNameFilter(tr("OFF mesh (*.off)"));
            dialog.setDefaultSuffix("off");
            if (dialog.exec() == QDialog::Accepted && !dialog.selectedFiles().isEmpty())
                (void)exportSpatialOperand(dialog.selectedFiles().front(), positioned);
        });
    };
    addOperandExport(tr("Export positioned operand..."), "actionExportPositionedOperand", true);
    addOperandExport(tr("Export operand at last published cut pose..."), "actionExportSpatialOperand", false);
    auto* demoReport = new QAction(tr("Export last demo report..."), this);
    demoReport->setObjectName("actionExportDemoReport");
    ui_->menuFile->addAction(demoReport);
    connect(demoReport, &QAction::triggered, this,
            [this]
            {
                if (spatialPreviewPending() || !impl_->lastDemo ||
                    !gaDemoReportTerminal(impl_->lastDemo->report().status))
                {
                    statusBar()->showMessage(tr("Finish or stop a demo before exporting its summary."));
                    return;
                }
                const auto path = reportPath(tr("Export last demo report"), "demo-report");
                if (!path.isEmpty())
                    (void)exportDemoReport(path);
            });
    auto* exportReport = ui_->actionExportReport;
    exportReport->setText(tr("Export last pose report..."));
    exportReport->setObjectName("actionExportPoseReport");
    connect(exportReport, &QAction::triggered, this,
            [this]
            {
                if (spatialPreviewPending() || !gaPoseReportTerminal(impl_->preview->poseState().status))
                {
                    statusBar()->showMessage(tr("Finish or stop a pose run before exporting its report."));
                    return;
                }
                const auto path = reportPath(tr("Export pose report"), "pose-report");
                if (!path.isEmpty())
                    (void)exportPoseReport(path);
            });
    auto* poseCut = new QAction(tr("Run sampled pose cut..."), this);
    poseCut->setObjectName("actionRunPoseCut");
    ui_->menuEdit->addAction(poseCut);
    connect(poseCut, &QAction::triggered, this,
            [this]
            {
                if (spatialPreviewPending() || impl_->preview->frame().meshes.empty() ||
                    !impl_->importedMeshes->currentItem())
                {
                    statusBar()->showMessage(
                        tr("Load a preview, select an operand, and wait for the current operation."));
                    return;
                }
                if (const auto settings = gaRequestPoseCut(this))
                    (void)runSelectedPoseCut(*settings);
            });
    auto* replayDemo = new QAction(tr("Run demo replay..."), this);
    replayDemo->setObjectName("actionReplayDemo");
    ui_->menuEdit->addAction(replayDemo);
    connect(replayDemo, &QAction::triggered, this,
            [this]
            {
                if (spatialPreviewPending())
                    return;
                const auto path = QFileDialog::getOpenFileName(this, tr("Run demo replay (replaces preview)"), {},
                                                               tr("GA demo replay (*.gademo)"));
                if (!path.isEmpty())
                    (void)runDemoReplay(path);
            });
    auto* exportDemo = new QAction(tr("Export last demo replay..."), this);
    exportDemo->setObjectName("actionExportDemoReplay");
    ui_->menuFile->addAction(exportDemo);
    connect(exportDemo, &QAction::triggered, this,
            [this]
            {
                if (spatialPreviewPending())
                    return;
                QFileDialog dialog(this, tr("Export last demo replay"));
                dialog.setAcceptMode(QFileDialog::AcceptSave);
                dialog.setNameFilter(tr("GA demo replay (*.gademo)"));
                dialog.setDefaultSuffix("gademo");
                if (dialog.exec() == QDialog::Accepted && !dialog.selectedFiles().isEmpty())
                    (void)exportDemoReplay(dialog.selectedFiles().front());
            });
    auto* random = new QAction(tr("Run random pose demo..."), this);
    random->setObjectName("actionRunRandomDemo");
    ui_->menuEdit->addAction(random);
    connect(random, &QAction::triggered, this,
            [this]
            {
                if (spatialPreviewPending())
                {
                    statusBar()->showMessage(tr("Wait for the current operation."));
                    return;
                }
                GARandomDemoSettings settings;
                QDialog dialog(this);
                dialog.setObjectName("randomPoseDialog");
                dialog.setWindowTitle(tr("Random pose demo"));
                QFormLayout layout(&dialog);
                QLabel note(tr("Replaces the preview with a cube and cuts it at each pose.\n"
                               "Export the replay to save the stock, cutter, and poses."));
                layout.addRow(&note);
                QDoubleSpinBox seed;
                seed.setObjectName("randomSeed");
                seed.setDecimals(0);
                seed.setRange(0, std::numeric_limits<std::uint32_t>::max());
                seed.setValue(settings.seed);
                layout.addRow(tr("Seed"), &seed);
                QSpinBox count;
                count.setObjectName("randomPoses");
                count.setRange(1, GARandomDemoSettings::MaximumPoses);
                count.setValue(static_cast<int>(settings.poses));
                layout.addRow(tr("Poses"), &count);
                QSpinBox depth;
                depth.setObjectName("randomDepth");
                depth.setRange(0, GARandomDemoSettings::MaximumPartitionDepth);
                depth.setValue(settings.partitionDepth);
                layout.addRow(tr("Octree depth"), &depth);
                QDoubleSpinBox rotation;
                rotation.setObjectName("randomRotation");
                rotation.setRange(0, 180);
                rotation.setValue(settings.rotationDegrees);
                layout.addRow(tr("Maximum local rotation (degrees)"), &rotation);
                QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
                layout.addRow(&buttons);
                connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
                connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
                if (dialog.exec() != QDialog::Accepted)
                    return;
                settings.seed = static_cast<std::uint32_t>(seed.value());
                settings.poses = static_cast<std::size_t>(count.value());
                settings.partitionDepth = static_cast<unsigned>(depth.value());
                settings.rotationDegrees = rotation.value();
                (void)runRandomDemo(settings);
            });
    auto* replay = new QAction(tr("Run random replay..."), this);
    replay->setObjectName("actionReplayRandomDemo");
    ui_->menuEdit->addAction(replay);
    connect(replay, &QAction::triggered, this,
            [this]
            {
                if (spatialPreviewPending())
                {
                    statusBar()->showMessage(tr("Wait for the current operation."));
                    return;
                }
                const auto path = QFileDialog::getOpenFileName(this, tr("Run random replay (replaces preview)"), {},
                                                               tr("GA random replay (*.garandom)"));
                if (!path.isEmpty())
                    (void)replayRandomDemo(path);
            });
    auto* saveRandom = new QAction(tr("Export last random replay..."), this);
    saveRandom->setObjectName("actionExportRandomReplay");
    ui_->menuFile->addAction(saveRandom);
    connect(saveRandom, &QAction::triggered, this,
            [this]
            {
                if (spatialPreviewPending())
                {
                    statusBar()->showMessage(tr("Finish or stop the current operation first."));
                    return;
                }
                if (!impl_->randomDemo->hasAcceptedRecipe())
                {
                    statusBar()->showMessage(tr("Run or replay a random demo before exporting."));
                    return;
                }
                QFileDialog dialog(this, tr("Export last random replay"));
                dialog.setAcceptMode(QFileDialog::AcceptSave);
                dialog.setNameFilter(tr("GA random replay (*.garandom)"));
                dialog.setDefaultSuffix("garandom");
                if (dialog.exec() == QDialog::Accepted && !dialog.selectedFiles().isEmpty())
                    (void)exportRandomReplay(dialog.selectedFiles().front());
            });
    auto* bunny = new QAction(tr("Run Bunny demo..."), this);
    bunny->setObjectName("actionRunBunnyDemo");
    ui_->menuEdit->addAction(bunny);
    connect(bunny, &QAction::triggered, this,
            [this]
            {
                if (spatialPreviewPending())
                {
                    statusBar()->showMessage(tr("Wait for the current operation."));
                    return;
                }
                const GABunnyRunSettings defaults;
                QDialog dialog(this);
                dialog.setObjectName("bunnyRunDialog");
                dialog.setWindowTitle(tr("Bunny carving demo"));
                QFormLayout layout(&dialog);
                QLabel explanation(
                    tr("Planning replaces the preview with new stock when it succeeds.\n"
                       "Bunny scan courtesy of Stanford University Computer Graphics Laboratory."));
                layout.addRow(&explanation);
                QComboBox detail;
                detail.setObjectName("bunnyDetail");
                detail.addItems({tr("Coarse"), tr("Fine")});
                layout.addRow(tr("Detail"), &detail);
                QSpinBox depth;
                depth.setObjectName("bunnyDepth");
                depth.setRange(0, GABunnyDemoSettings::MaximumPartitionDepth);
                depth.setValue(defaults.partitionDepth);
                layout.addRow(tr("Octree depth"), &depth);
                QCheckBox axes;
                axes.setObjectName("bunnyAxes");
                axes.setChecked(defaults.threeAxes);
                layout.addRow(tr("Alternate Z / X / Y layers (off = fixed Z)"), &axes);
                QCheckBox cut;
                cut.setObjectName("bunnyCut");
                cut.setChecked(defaults.cutDuringReorientation);
                layout.addRow(tr("Cut at rotation samples"), &cut);
                QDoubleSpinBox angle;
                angle.setObjectName("bunnyAngle");
                angle.setRange(1, 90);
                angle.setValue(defaults.rotationStepDegrees);
                angle.setSuffix(tr(" degrees"));
                layout.addRow(tr("Maximum rotation step"), &angle);
                QCheckBox precision;
                precision.setObjectName("bunnyQuantizeInput");
                precision.setChecked(defaults.quantizeInput);
                precision.setToolTip(tr("Round stock and tool coordinates and pose translations to 1/%1, "
                                        "and quaternion components to 1/%2. Clear to retain binary64 input.")
                                         .arg(GAMeshCarvingPolicy::DefaultCoordinateDenominator)
                                         .arg(GAMeshCarvingPolicy::DefaultQuaternionDenominator));
                layout.addRow(tr("Use fixed input precision"), &precision);
                const auto updateTurnControls = [&]
                {
                    cut.setEnabled(axes.isChecked());
                    angle.setEnabled(axes.isChecked() && cut.isChecked());
                };
                connect(&axes, &QCheckBox::toggled, &dialog, updateTurnControls);
                connect(&cut, &QCheckBox::toggled, &dialog, updateTurnControls);
                QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
                layout.addRow(&buttons);
                connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
                connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
                if (dialog.exec() == QDialog::Accepted)
                    (void)runBunnyDemo({static_cast<unsigned>(detail.currentIndex()),
                                        static_cast<unsigned>(depth.value()), axes.isChecked(), cut.isChecked(),
                                        angle.value(), precision.isChecked()});
            });
    auto* sphere = new QAction(tr("Run Sphere demo..."), this);
    sphere->setObjectName("actionRunSphereDemo");
    ui_->menuEdit->addAction(sphere);
    connect(sphere, &QAction::triggered, this,
            [this]
            {
                if (spatialPreviewPending())
                {
                    statusBar()->showMessage(tr("Wait for the current operation."));
                    return;
                }
                bool ok = false;
                const int level = QInputDialog::getInt(
                    this, tr("Sphere demo"),
                    tr("Level 1–10: 32–16,384 cutting planes. Replaces the preview with a new cube."), 1, 1,
                    GASphereDemoSettings::LevelCount, 1, &ok);
                if (!ok)
                    return;
                const int depth =
                    QInputDialog::getInt(this, tr("Sphere prepartition"), tr("Octree depth (0: no prepartition)"), 1, 0,
                                         GASphereDemoSettings::MaximumPartitionDepth, 1, &ok);
                if (ok)
                    (void)runSphereDemo(static_cast<unsigned>(level), static_cast<unsigned>(depth));
            });
    auto* fit = new QAction(tr("Fit All"), impl_->viewport);
    fit->setObjectName("actionFitSpatialPreview");
    fit->setShortcut(QKeySequence(Qt::Key_F));
    fit->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    impl_->viewport->addAction(fit);
    ui_->menuView->addAction(fit);
    connect(fit, &QAction::triggered, this,
            [this]
            {
                (void)applySpatialViewCommand({GAViewCommandType::FitAll});
            });
    auto* toolbar = addToolBar(tr("Geometry"));
    toolbar->setObjectName("geometryToolBar");
    toolbar->setMovable(false);
    toolbar->setToolButtonStyle(Qt::ToolButtonTextOnly);
    toolbar->setStyleSheet(QStringLiteral(
        "QToolBar { background: palette(window); border: 0; border-bottom: 1px solid palette(midlight);"
        " spacing: 2px; padding: 0; }"
        "QToolBar::separator { background: transparent; width: 6px; }"
        "QToolButton { background: transparent; border: 0; border-bottom: 2px solid transparent;"
        " margin: 0; padding: 2px 7px; }"
        "QToolButton:enabled:hover { background: palette(midlight); }"
        "QToolButton:pressed, QToolButton:focus { background: palette(highlight); color: palette(highlighted-text); }"
        "QToolButton:checked { border-bottom-color: #ff9c56; }"));
    toolbar->addAction(ui_->actionopen_file);
    toolbar->addSeparator();
    auto* cameraTools = new QActionGroup(toolbar);
    auto* orbit = toolbar->addAction(tr("Orbit"));
    orbit->setObjectName("actionOrbitTool");
    impl_->panTool = toolbar->addAction(tr("Pan"));
    impl_->panTool->setObjectName("actionPanTool");
    for (auto* tool : {orbit, impl_->panTool})
    {
        tool->setCheckable(true);
        cameraTools->addAction(tool);
    }
    orbit->setChecked(true);
    toolbar->addAction(fit);
    toolbar->addSeparator();
    toolbar->addAction(tr("Zoom Out"), this, [this] { (void)applySpatialViewCommand({GAViewCommandType::Zoom, 0, 0, -1}); });
    toolbar->addAction(tr("Zoom In"), this, [this] { (void)applySpatialViewCommand({GAViewCommandType::Zoom, 0, 0, 1}); });
    connect(ui_->actionChangeTarget, &QAction::triggered, this, [this] { (void)previewSelectedMesh(); });
    connect(ui_->actionReset, &QAction::triggered, this,
            [this]
            {
                if (impl_->repair->pending())
                {
                    impl_->repair->cancel();
                    statusBar()->showMessage(tr("Mesh repair cancelled."));
                    return;
                }
                if (impl_->helical->pending())
                {
                    impl_->helical->cancel();
                    statusBar()->showMessage(
                        tr("Cancelling helical generation; waiting for private work to finish..."));
                    return;
                }
                if (impl_->meshExport->pending())
                {
                    statusBar()->showMessage(tr("Finishing the current result export..."));
                    return;
                }
                if (impl_->replayDemo->active())
                    impl_->replayDemo->cancel();
                else if (impl_->bunnyDemo->active())
                    impl_->bunnyDemo->cancel();
                else if (impl_->randomDemo->active())
                    impl_->randomDemo->cancel();
                else if (impl_->sphereDemo->active())
                    impl_->sphereDemo->cancel();
                else
                    impl_->preview->cancel();
                if (!impl_->poseProgress->isHidden())
                    updatePoseProgress();
            });
    connect(ui_->actionDoboolean, &QAction::triggered, this,
            [this]
            {
                (void)subtractSelectedMesh();
            });
    connect(ui_->actionSubdivideMesh, &QAction::triggered, this,
            [this]
            {
                bool ok = false;
                const int depth =
                    QInputDialog::getInt(this, tr("Prepartition"), tr("Depth from the original root"), 1, 1,
                                         static_cast<int>(GASpatialSessionPolicy{}.subdivision.maxDepth), 1, &ok);
                if (ok)
                    (void)subdividePreview(static_cast<unsigned>(depth));
            });
    for (auto* action : {ui_->actionWireFrame, ui_->actionShowNormals, ui_->actionShowNormalMap})
        connect(action, &QAction::toggled, this,
                [this]
                {
                    refreshSpatialFrame();
                });
#else
    ui_->actionGouraudShading->setChecked(true);
    ui_->actionChangeTarget->setEnabled(false);
    ui_->actionReset->setEnabled(false);
    ui_->actionDoboolean->setEnabled(false);
    ui_->actionSubdivideMesh->setEnabled(false);
#endif
}

#ifdef GA_APP_MESH_IMPORT
bool geomart::GeometryArtistMain::initializeFileImport(const QString& pluginPath)
{
#ifdef GA_APP_SPATIAL_PREVIEW
    if (impl_->meshExport->pending())
    {
        impl_->error = tr("Cannot replace the file plugin during result export.");
        return false;
    }
#endif
    if (impl_->data.size() != 0 || impl_->artifacts.size() != 0)
    {
        impl_->error = tr("Cannot replace the file plugin while imported data is present.");
        return false;
    }
    impl_->ready = false;
    ui_->actionopen_file->setEnabled(false);
    impl_->files.shutdown();
    impl_->loader.unload();
    impl_->filter.clear();
    impl_->error.clear();

    const auto fail = [this](const QString& message)
    {
        impl_->error = message;
        impl_->files.shutdown();
        impl_->loader.unload();
        ui_->actionopen_file->setToolTip(message);
        statusBar()->showMessage(message);
        return false;
    };
    if (pluginPath.isEmpty())
    {
        return fail(tr("Mesh import is unavailable: build the CGAL file plugin and keep it in plugins/file."));
    }
    try
    {
        if (!impl_->loader.load(pluginPath.toUtf8().toStdString()))
        {
            return fail(tr("Cannot load the mesh file plugin: %1")
                            .arg(QString::fromStdString(impl_->loader.errorString())));
        }
        if (!impl_->files.init())
        {
            return fail(tr("Cannot initialize the file service."));
        }
        QStringList patterns;
        for (std::size_t i = 0; i < impl_->loader.codecCount(); ++i)
        {
            auto* codec = impl_->loader.codec(i);
            const auto& descriptor = codec->descriptor();
            const auto capabilities = static_cast<std::uint32_t>(descriptor.capabilities);
            const auto required = static_cast<std::uint32_t>(GAFileCapability::Read | GAFileCapability::Mesh);
            if ((capabilities & required) != required)
            {
                continue;
            }
            if (!impl_->files.registerCodec(codec))
            {
                return fail(tr("Could not register a mesh file codec."));
            }
            for (std::size_t j = 0; j < descriptor.extensionCount; ++j)
            {
                patterns.push_back("*." + QString::fromUtf8(descriptor.extensions[j]));
            }
        }
        patterns.removeDuplicates();
        if (patterns.isEmpty())
        {
            return fail(tr("The plugin provides no readable mesh formats."));
        }
        impl_->filter = tr("Mesh files (%1)").arg(patterns.join(' '));
        impl_->ready = true;
        ui_->actionopen_file->setEnabled(true);
        ui_->actionopen_file->setToolTip(tr("Import mesh geometry into the workbench"));
        statusBar()->showMessage(tr("Ready to import a mesh. Geometry only; source attributes may be discarded."));
        return true;
    }
    catch (const std::exception& error)
    {
        return fail(tr("File plugin initialization failed: %1").arg(QString::fromUtf8(error.what())));
    }
}

QString geomart::GeometryArtistMain::fileImportError() const
{
    return impl_->error;
}

GAImportResult geomart::GeometryArtistMain::importFile(const QString& filePath)
{
#ifdef GA_APP_SPATIAL_PREVIEW
    if (impl_->repair->pending())
        return {GAFileStatus::Unsupported, GAInvalidArtifactId, "Mesh repair is in progress"};
    if (impl_->helical->pending())
        return {GAFileStatus::Unsupported, GAInvalidArtifactId, "Helical mesh generation is in progress"};
    if (impl_->meshExport->pending())
        return {GAFileStatus::Unsupported, GAInvalidArtifactId, "Result export is using the file service"};
#endif
    // Empty selection means cancellation, not a failed file operation.
    if (filePath.isEmpty())
    {
        return {GAFileStatus::Cancelled, GAInvalidArtifactId, "Import cancelled"};
    }
    if (!impl_->ready)
    {
        return {GAFileStatus::Unsupported, GAInvalidArtifactId, impl_->error.toStdString()};
    }
    ImportCursor cursor;
    const QByteArray path = filePath.toUtf8();
    auto result = impl_->importer.execute(path.constData());
    if (result.status != GAFileStatus::Success)
    {
        statusBar()->showMessage(tr("Import failed: %1").arg(QString::fromStdString(result.message)));
        return result;
    }
    const auto handle = impl_->artifacts.dataHandle(result.artifact);
    const auto mesh = std::dynamic_pointer_cast<const GAMeshDataObject>(impl_->data.access(handle));
    if (!mesh)
    {
        (void)impl_->artifacts.remove(result.artifact);
        (void)impl_->data.release(handle);
        return {GAFileStatus::Unsupported, GAInvalidArtifactId, "The imported object is not a triangle mesh"};
    }
    const QString summary = tr("%1 — %2 vertices, %3 triangles")
                                .arg(QFileInfo(filePath).fileName())
                                .arg(static_cast<qulonglong>(mesh->vertexCount()))
                                .arg(static_cast<qulonglong>(mesh->indexCount() / 3));
    auto* item = new QListWidgetItem(summary, impl_->importedMeshes);
    item->setData(Qt::UserRole, QVariant::fromValue(static_cast<qulonglong>(result.artifact)));
    item->setToolTip(filePath);
    impl_->importedMeshes->setCurrentItem(item);
    statusBar()->showMessage(tr("Imported %1.").arg(summary));
    return result;
}

void geomart::GeometryArtistMain::openFile()
{
    if (!impl_->ready)
    {
        return;
    }
    const QString path = QFileDialog::getOpenFileName(this, tr("Open Mesh"), {}, impl_->filter);
    if (path.isEmpty())
    {
        return;
    }
    const auto result = importFile(path);
    if (result.status != GAFileStatus::Success)
    {
        QMessageBox::warning(this, tr("Mesh import failed"), QString::fromStdString(result.message));
    }
}

std::size_t geomart::GeometryArtistMain::artifactCount() const noexcept
{
    return impl_->artifacts.size();
}

std::size_t geomart::GeometryArtistMain::dataObjectCount() const noexcept
{
    return impl_->data.size();
}
#endif

#ifdef GA_APP_SPATIAL_PREVIEW
bool geomart::GeometryArtistMain::previewSelectedMesh()
{
    return submitSelectedSpatialMesh(true);
}
bool geomart::GeometryArtistMain::subtractSelectedMesh()
{
    return submitSelectedSpatialMesh(false);
}
bool geomart::GeometryArtistMain::submitSelectedSpatialMesh(bool replace)
{
    if (spatialPreviewPending())
        return false;
    auto* item = impl_->importedMeshes->currentItem();
    if (!item)
    {
        statusBar()->showMessage(tr("Select an imported mesh first."));
        return false;
    }
    const auto artifact = static_cast<GAArtifactId>(item->data(Qt::UserRole).toULongLong());
    const auto data = impl_->data.access(impl_->artifacts.dataHandle(artifact));
    const bool accepted = replace ? impl_->preview->load(data) : impl_->preview->subtract(data);
    if (accepted)
    {
        impl_->poseProgress->hide();
        impl_->fitNextPublication = replace;
    }
    statusBar()->showMessage(accepted ? tr("Preparing solid in the background...")
                                      : tr("Preview is busy or no scene is loaded."));
    return accepted;
}
bool geomart::GeometryArtistMain::subdividePreview(unsigned depth)
{
    if (spatialPreviewPending())
        return false;
    const bool accepted = impl_->preview->subdivide(depth);
    if (accepted)
        impl_->poseProgress->hide();
    statusBar()->showMessage(accepted
                                 ? tr("Preparing spatial partitions...")
                                 : tr("Cannot subdivide: preview is busy, empty, or the depth exceeds its policy."));
    return accepted;
}
void geomart::GeometryArtistMain::pumpSpatialPreview()
{
    const auto updateRestore = qScopeGuard([this] { impl_->restoreStock->setEnabled(canRestoreInitialStock()); });
    try
    {
        if (impl_->meshExport->pending())
        {
            impl_->meshExport->poll();
            if (!impl_->meshExport->pending())
                statusBar()->showMessage(impl_->meshExport->error().isEmpty()
                                             ? tr("Mesh exported.")
                                             : tr("Mesh export failed: %1").arg(impl_->meshExport->error()));
            return;
        }
        if (impl_->repair->pending())
        {
            impl_->repair->poll();
            if (impl_->repair->pending())
                return;
            if (auto mesh = impl_->repair->takeMesh())
            {
                const auto& report = impl_->repair->report();
                const auto summary = tr("Repaired mesh — %1 vertices, %2 triangles")
                                         .arg(static_cast<qulonglong>(report.outputVertices))
                                         .arg(static_cast<qulonglong>(report.outputTriangles));
                impl_->publishMesh(std::move(mesh), "Repaired mesh", summary,
                                   tr("Select to preview or use as an operand."));
                statusBar()->showMessage(tr("Repair: %1 merged vertices, %2 degenerate and %3 duplicate triangles "
                                            "removed; %4 holes filled. Stock unchanged.")
                                             .arg(static_cast<qulonglong>(report.mergedVertices))
                                             .arg(static_cast<qulonglong>(report.removedDegenerateTriangles))
                                             .arg(static_cast<qulonglong>(report.removedDuplicateTriangles))
                                             .arg(static_cast<qulonglong>(report.filledHoles)));
            }
            else
                statusBar()->showMessage(
                    impl_->repair->status() == GAGeometryStatus::Cancelled
                        ? tr("Mesh repair cancelled.")
                        : tr("Mesh repair failed: %1").arg(QString::fromStdString(impl_->repair->error())));
            return;
        }
        if (impl_->helical->pending())
        {
            impl_->helical->poll();
            if (impl_->helical->pending())
                return;
            if (auto mesh = impl_->helical->takeMesh())
            {
                const auto& report = impl_->helical->report();
                const auto summary = tr("Helical mesh — %1 vertices, %2 triangles")
                                         .arg(static_cast<qulonglong>(report.vertices))
                                         .arg(static_cast<qulonglong>(report.triangles));
                impl_->publishMesh(std::move(mesh), "Helical mesh", summary,
                                   tr("Generated +Y helix; select as an operand or load into preview."));
                statusBar()->showMessage(tr("%1; generation %2 ms, validation %3 ms. Stock unchanged.")
                                             .arg(summary)
                                             .arg(report.generationMs)
                                             .arg(report.validationMs));
            }
            else
                statusBar()->showMessage(
                    impl_->helical->error().empty()
                        ? tr("Helical generation cancelled.")
                        : tr("Helical generation failed: %1").arg(QString::fromStdString(impl_->helical->error())));
            return;
        }
        if (impl_->preview->poll())
        {
            if (const auto bounds = impl_->preview->bounds())
                (void)impl_->camera.setBounds(bounds->min, bounds->max, impl_->fitNextPublication);
            impl_->fitNextPublication = false;
            refreshSpatialFrame();
        }
        if (!impl_->preview->pending())
            impl_->fitNextPublication = false;
        if (impl_->replayDemo->active())
        {
            const bool wasLoading = impl_->replayDemo->loading();
            impl_->replayDemo->advance();
            if (!wasLoading && impl_->replayDemo->loading())
                impl_->fitNextPublication = true;
            if (impl_->replayDemo->cutting())
                impl_->poseProgress->show();
            if (!impl_->replayDemo->error().empty())
            {
                statusBar()->showMessage(QString::fromStdString(impl_->replayDemo->error()));
                return;
            }
        }
        const bool bunnyWasPlanning = impl_->bunnyDemo->planning();
        const bool bunnyWasActive = impl_->bunnyDemo->active();
        impl_->bunnyDemo->advance();
        if (bunnyWasPlanning && impl_->bunnyDemo->loading())
        {
            impl_->fitNextPublication = true;
            statusBar()->showMessage(tr("Preparing Bunny stock and partitions..."));
        }
        if (impl_->bunnyDemo->cutting())
            impl_->poseProgress->show();
        if (bunnyWasActive && !impl_->bunnyDemo->error().empty())
        {
            statusBar()->showMessage(QString::fromStdString(impl_->bunnyDemo->error()));
            return;
        }
        if (impl_->randomDemo->active())
        {
            const bool wasLoading = impl_->randomDemo->loading();
            impl_->randomDemo->advance();
            if (!wasLoading && impl_->randomDemo->loading())
                impl_->fitNextPublication = true;
            if (impl_->randomDemo->cutting())
                impl_->poseProgress->show();
            if (!impl_->randomDemo->error().empty())
            {
                statusBar()->showMessage(QString::fromStdString(impl_->randomDemo->error()));
                return;
            }
        }
        const bool demoWasActive = impl_->sphereDemo->active();
        impl_->sphereDemo->advance();
        if (impl_->sphereDemo->cutting())
            impl_->poseProgress->show();
        else if (demoWasActive && !impl_->sphereDemo->error().empty())
        {
            statusBar()->showMessage(QString::fromStdString(impl_->sphereDemo->error()));
            return;
        }
        if (!impl_->poseProgress->isHidden())
            updatePoseProgress();
        else if (!spatialPreviewPending())
        {
            const auto error = spatialPreviewError();
            const auto operandError = impl_->preview->operandDisplayError();
            if (error.isEmpty() && !operandError.empty())
                statusBar()->showMessage(tr("Operand display unavailable: %1").arg(QString::fromStdString(operandError)));
            else
                statusBar()->showMessage(error.isEmpty() ? tr("Preview ready.") : error);
        }
    }
    catch (const std::exception& error)
    {
        statusBar()->showMessage(QString::fromUtf8(error.what()));
    }
}

bool geomart::GeometryArtistMain::runRandomDemo(GARandomDemoSettings settings)
{
    if (spatialPreviewPending())
        return false;
    if (!impl_->randomDemo->start(settings))
    {
        statusBar()->showMessage(QString::fromStdString(impl_->randomDemo->error()));
        return false;
    }
    impl_->fitNextPublication = true;
    impl_->lastDemo = impl_->randomDemo.get();
    impl_->poseProgress->hide();
    return true;
}

bool geomart::GeometryArtistMain::replayRandomDemo(const QString& path)
{
    if (path.isEmpty() || spatialPreviewPending())
        return false;
    if (!impl_->randomDemo->replayFile(QFileInfo(path).filesystemFilePath()))
        return false;
    impl_->lastDemo = impl_->randomDemo.get();
    impl_->fitNextPublication = false;
    impl_->poseProgress->hide();
    statusBar()->showMessage(tr("Loading random replay in the background..."));
    return true;
}

bool geomart::GeometryArtistMain::runDemoReplay(const QString& path)
{
    if (path.isEmpty() || spatialPreviewPending())
        return false;
    if (!impl_->replayWorkflow.startFile(QFileInfo(path).filesystemFilePath(), *impl_->replayDemo))
        return false;
    impl_->lastDemo = impl_->replayDemo.get();
    impl_->fitNextPublication = false;
    impl_->poseProgress->hide();
    statusBar()->showMessage(tr("Loading demo replay in the background..."));
    return true;
}

bool geomart::GeometryArtistMain::repairSelectedMesh(const GAMeshInputRepairOptions& options)
{
    if (spatialPreviewPending())
        return false;
    auto* item = impl_->importedMeshes->currentItem();
    if (!item)
        return false;
    const auto artifact = static_cast<GAArtifactId>(item->data(Qt::UserRole).toULongLong());
    if (!impl_->repair->start(impl_->data.access(impl_->artifacts.dataHandle(artifact)), options))
        return false;
    impl_->poseProgress->hide();
    statusBar()->showMessage(tr("Repairing selected mesh..."));
    return true;
}
QString geomart::GeometryArtistMain::meshRepairError() const
{
    return QString::fromStdString(impl_->repair->error());
}
bool geomart::GeometryArtistMain::generateHelicalMesh(const GAHelicalMeshRequest& request)
{
    if (spatialPreviewPending())
        return false;
    if (!impl_->helical->start(request))
        return false;
    impl_->poseProgress->hide();
    statusBar()->showMessage(tr("Generating and validating helical mesh in background..."));
    return true;
}
QString geomart::GeometryArtistMain::helicalMeshError() const
{
    return QString::fromStdString(impl_->helical->error());
}

bool geomart::GeometryArtistMain::exportSpatialMesh(const QString& path, bool unite)
{
    return startStockExport(path, unite, nullptr);
}

bool geomart::GeometryArtistMain::exportRepairedSpatialMesh(const QString& path, const GAMeshInputRepairOptions& options)
{
    return startStockExport(path, true, &options);
}

bool geomart::GeometryArtistMain::startStockExport(const QString& path, bool unite, const GAMeshInputRepairOptions* repair)
{
    if (path.isEmpty() || !impl_->ready || spatialPreviewPending())
        return false;
    try
    {
        auto snapshot = impl_->preview->captureWorldMesh();
        const bool started = repair
            ? impl_->meshExport->startRepairedUnion(std::move(snapshot), path,
                                                   std::make_shared<GACgalMeshInputRepairer>(), *repair)
            : impl_->meshExport->start(std::move(snapshot), path, unite);
        if (!started)
        {
            statusBar()->showMessage(impl_->meshExport->error());
            return false;
        }
        statusBar()->showMessage(tr("Exporting result mesh in background..."));
        return true;
    }
    catch (const std::exception& e)
    {
        statusBar()->showMessage(QString::fromUtf8(e.what()));
        return false;
    }
}

bool geomart::GeometryArtistMain::exportPositionedOperand(const QString& path)
{
    return exportSpatialOperand(path, true);
}

bool geomart::GeometryArtistMain::exportSpatialOperand(const QString& path, bool positioned)
{
    if (path.isEmpty() || !impl_->ready || spatialPreviewPending())
        return false;
    auto snapshot = positioned ? impl_->preview->capturePositionedOperand() : impl_->preview->captureOperand();
    if (!snapshot)
    {
        statusBar()->showMessage(positioned ? tr("No positioned operand is available.")
                                            : tr("No cutting step has been published."));
        return false;
    }
    if (!impl_->meshExport->startOperand(std::move(*snapshot), path))
    {
        statusBar()->showMessage(impl_->meshExport->error());
        return false;
    }
    statusBar()->showMessage(positioned ? tr("Exporting operand at its current pose...")
                                        : tr("Exporting operand at the last published cut pose..."));
    return true;
}

QString geomart::GeometryArtistMain::spatialMeshExportError() const
{
    return impl_->meshExport->error();
}

bool geomart::GeometryArtistMain::exportDemoReplay(const QString& path)
{
    if (path.isEmpty() || spatialPreviewPending())
        return false;
    if (!impl_->lastDemo)
        return false;
    try
    {
        const auto bytes = QByteArray::fromStdString(impl_->replayWorkflow.save(*impl_->lastDemo));
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        {
            statusBar()->showMessage(tr("Demo replay save failed: %1").arg(file.errorString()));
            return false;
        }
        return true;
    }
    catch (const std::exception& error)
    {
        statusBar()->showMessage(QString::fromUtf8(error.what()));
        return false;
    }
}

bool geomart::GeometryArtistMain::exportRandomReplay(const QString& path)
{
    if (path.isEmpty() || spatialPreviewPending())
        return false;
    try
    {
        const auto bytes = QByteArray::fromStdString(impl_->randomDemo->replayText());
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        {
            statusBar()->showMessage(tr("Random replay save failed: %1").arg(file.errorString()));
            return false;
        }
        statusBar()->showMessage(tr("Saved accepted random inputs: %1").arg(path));
        return true;
    }
    catch (const std::exception& e)
    {
        statusBar()->showMessage(QString::fromUtf8(e.what()));
        return false;
    }
}

bool geomart::GeometryArtistMain::runBunnyDemo(GABunnyRunSettings settings)
{
    if (spatialPreviewPending())
        return false;
    try
    {
        GABunnyDemoSettings request;
        request.partitionDepth = settings.partitionDepth;
        request.policy = gaBunnyDetailPolicy(settings.detail);
        request.policy.orientation =
            settings.threeAxes ? GACarvingOrientation::ThreeAxes : GACarvingOrientation::FixedZ;
        request.policy.cutDuringReorientation = settings.cutDuringReorientation;
        request.policy.maximumRotationStepDegrees = settings.rotationStepDegrees;
        if (!settings.quantizeInput)
        {
            request.policy.stockPrecision = {};
            request.policy.sourcePrecision = {};
            request.policy.posePrecision = {};
        }
        const auto path = QDir(QCoreApplication::applicationDirPath()).filePath("resources/bunny/stanford_bunny_sealed.off");
        if (!impl_->bunnyDemo->start(QFileInfo(path).filesystemFilePath(), request))
        {
            statusBar()->showMessage(QString::fromStdString(impl_->bunnyDemo->error()));
            return false;
        }
        impl_->lastDemo = impl_->bunnyDemo.get();
        impl_->poseProgress->hide();
        statusBar()->showMessage(tr("Planning Bunny cuts in the background..."));
        return true;
    }
    catch (const std::exception& e)
    {
        statusBar()->showMessage(QString::fromUtf8(e.what()));
        return false;
    }
}

bool geomart::GeometryArtistMain::runSphereDemo(unsigned level, unsigned partitionDepth)
{
    if (spatialPreviewPending())
        return false;
    if (!impl_->sphereDemo->start({level, partitionDepth}))
    {
        statusBar()->showMessage(QString::fromStdString(impl_->sphereDemo->error()));
        return false;
    }
    impl_->fitNextPublication = true;
    impl_->lastDemo = impl_->sphereDemo.get();
    impl_->poseProgress->hide();
    statusBar()->showMessage(tr("Preparing Sphere stock and partitions..."));
    return true;
}

namespace
{
ga::coordinates::FrameTransformSnapshot placementPath(const GASpatialPlacementSettings& settings)
{
    ga::coordinates::RigidPose pose;
    pose.translation = {settings.translation[0], settings.translation[1], settings.translation[2]};
    pose.rotation = ga::coordinates::axisAngle({settings.axis[0], settings.axis[1], settings.axis[2]},
                                               settings.rotationRadians);
    ga::coordinates::FrameTransformSnapshot path;
    path.steps.push_back({pose, false});
    return path;
}
} // namespace

bool geomart::GeometryArtistMain::canRestoreInitialStock() const
{
    return !spatialPreviewPending() && impl_->preview->hasInitialStock();
}

bool geomart::GeometryArtistMain::restoreInitialStock()
{
    if (spatialPreviewPending() || !impl_->preview->restoreInitialStock())
        return false;
    impl_->fitNextPublication = false;
    impl_->poseProgress->hide();
    impl_->restoreStock->setEnabled(false);
    statusBar()->showMessage(tr("Restoring the initial stock at its current pose..."));
    return true;
}

bool geomart::GeometryArtistMain::mergeSpatialPartitions()
{
    if (spatialPreviewPending())
        return false;
    if (!impl_->preview->mergePartitions())
    {
        statusBar()->showMessage(tr("There are no stock partitions to merge."));
        return false;
    }
    impl_->fitNextPublication = false;
    impl_->poseProgress->hide();
    statusBar()->showMessage(tr("Merging stock partitions..."));
    return true;
}

bool geomart::GeometryArtistMain::setStockPlacement(const GASpatialPlacementSettings& settings)
{
    if (spatialPreviewPending())
        return false;
    try
    {
        if (!impl_->preview->setStockPlacement(placementPath(settings)))
        {
            const auto error = impl_->preview->error();
            statusBar()->showMessage(error.empty() ? tr("Load a stock preview before setting its pose.")
                                                   : QString::fromStdString(error));
            return false;
        }
        impl_->fitNextPublication = false;
        impl_->poseProgress->hide();
        pumpSpatialPreview();
        return true;
    }
    catch (const std::exception& error)
    {
        statusBar()->showMessage(QString::fromUtf8(error.what()));
        return false;
    }
}

bool geomart::GeometryArtistMain::placeSelectedOperand(const GASpatialPlacementSettings& settings, bool reusePositioned)
{
    if (spatialPreviewPending())
        return false;
    try
    {
        auto path = placementPath(settings);
        bool accepted = false;
        if (reusePositioned)
            accepted = impl_->preview->repositionOperand(std::move(path));
        else if (auto* item = impl_->importedMeshes->currentItem())
        {
            const auto artifact = static_cast<GAArtifactId>(item->data(Qt::UserRole).toULongLong());
            accepted = impl_->preview->placeOperand(impl_->data.access(impl_->artifacts.dataHandle(artifact)),
                                                    std::move(path));
        }
        if (!accepted)
        {
            statusBar()->showMessage(reusePositioned ? tr("Place or cut with an operand first.")
                                                     : tr("Select an imported operand first."));
            return false;
        }
        impl_->fitNextPublication = false;
        impl_->poseProgress->hide();
        statusBar()->showMessage(tr("Preparing operand placement; stock is unchanged."));
        return true;
    }
    catch (const std::exception& error)
    {
        statusBar()->showMessage(QString::fromUtf8(error.what()));
        return false;
    }
}

bool geomart::GeometryArtistMain::subtractPositionedOperand()
{
    if (spatialPreviewPending())
        return false;
    if (!impl_->preview->subtractPositionedOperand())
    {
        statusBar()->showMessage(tr("Load stock and position an operand before cutting."));
        return false;
    }
    impl_->fitNextPublication = false;
    impl_->poseProgress->hide();
    statusBar()->showMessage(tr("Subtracting at the current operand position..."));
    return true;
}

bool geomart::GeometryArtistMain::runSelectedPoseCut(const GAPoseCutSettings& settings)
{
    if (spatialPreviewPending())
        return false;
    auto* item = impl_->importedMeshes->currentItem();
    if (!item)
        return false;
    try
    {
        using namespace ga::coordinates;
        const auto artifact = static_cast<GAArtifactId>(item->data(Qt::UserRole).toULongLong());
        const auto data = impl_->data.access(impl_->artifacts.dataHandle(artifact));
        GASpatialPreviewMotion motion;
        RigidPose end;
        end.translation = {settings.translation[0], settings.translation[1], settings.translation[2]};
        end.rotation = axisAngle({settings.axis[0], settings.axis[1], settings.axis[2]}, settings.rotationRadians);
        motion.waypoints = {RigidPose{}, end};
        motion.policy.sampling.maximumTranslationStep = settings.translationStep;
        motion.policy.sampling.maximumRotationStepRadians = settings.rotationStepRadians;
        const bool accepted = impl_->preview->runPoses(data, std::move(motion));
        if (accepted)
        {
            impl_->poseProgress->show();
            updatePoseProgress();
        }
        else
            statusBar()->showMessage(tr("Pose cut rejected: preview busy or no scene loaded."));
        return accepted;
    }
    catch (const std::exception& error)
    {
        statusBar()->showMessage(QString::fromUtf8(error.what()));
        return false;
    }
}
QString geomart::GeometryArtistMain::reportPath(const QString& title, const QString& suggestedName)
{
    QFileDialog dialog(this, title);
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setNameFilters({tr("JSON report (*.json)"), tr("Markdown report (*.md)")});
    dialog.setDefaultSuffix("json");
    dialog.selectFile(suggestedName);
    connect(&dialog, &QFileDialog::filterSelected, &dialog, [&dialog](const QString& filter)
    {
        dialog.setDefaultSuffix(filter.contains("*.md") ? "md" : "json");
    });
    if (dialog.exec() == QDialog::Accepted && !dialog.selectedFiles().isEmpty())
        return dialog.selectedFiles().front();
    return {};
}

namespace
{
bool reportIsMarkdown(const QString& path)
{
    const auto suffix = QFileInfo(path).suffix().toLower();
    if (suffix != "json" && suffix != "md")
        throw std::invalid_argument("Report extension must be .json or .md");
    return suffix == "md";
}
void writeReport(const QString& path, const std::string& text)
{
    const auto bytes = QByteArray::fromStdString(text);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        throw std::runtime_error(QObject::tr("Report save failed: %1").arg(file.errorString()).toStdString());
}
} // namespace

bool geomart::GeometryArtistMain::exportDemoReport(const QString& path)
{
    const auto* report = impl_->lastDemo ? &impl_->lastDemo->report() : nullptr;
    if (path.isEmpty() || spatialPreviewPending() || !report || !gaDemoReportTerminal(report->status))
        return false;
    try
    {
        writeReport(path, reportIsMarkdown(path) ? gaDemoReportMarkdown(*report) : gaDemoReportJson(*report));
        statusBar()->showMessage(tr("Saved demo summary: %1").arg(path));
        return true;
    }
    catch (const std::exception& error)
    {
        statusBar()->showMessage(QString::fromUtf8(error.what()));
        return false;
    }
}

bool geomart::GeometryArtistMain::exportPoseReport(const QString& path)
{
    if (path.isEmpty())
        return false;
    if (spatialPreviewPending() || !gaPoseReportTerminal(impl_->preview->poseState().status))
    {
        statusBar()->showMessage(tr("Finish or stop a pose run before exporting its report."));
        return false;
    }
    try
    {
        const auto state = impl_->preview->poseState();
        writeReport(path, reportIsMarkdown(path) ? gaPoseReportMarkdown(state) : gaPoseReportJson(state));
        statusBar()->showMessage(tr("Saved pose report: %1").arg(path));
        return true;
    }
    catch (const std::exception& error)
    {
        statusBar()->showMessage(QString::fromUtf8(error.what()));
        return false;
    }
}

std::size_t geomart::GeometryArtistMain::publishedPoseCount() const
{
    return impl_->preview->poseState().published;
}

void geomart::GeometryArtistMain::updatePoseProgress()
{
    const auto state = impl_->preview->poseState();
    if (state.status == GASpatialPreviewPoseStatus::Preparing)
    {
        impl_->poseProgress->setRange(0, 0);
        statusBar()->showMessage(tr("Preparing sampled poses in the background..."));
        return;
    }

    impl_->poseProgress->setRange(0, static_cast<int>(std::max<std::size_t>(1, state.planned)));
    impl_->poseProgress->setValue(static_cast<int>(state.published));
    QString status;
    switch (state.status)
    {
    case GASpatialPreviewPoseStatus::Running:
        status = tr("Running");
        break;
    case GASpatialPreviewPoseStatus::Completed:
        status = tr("Completed");
        break;
    case GASpatialPreviewPoseStatus::Cancelled:
        status = tr("Cancelled (published cuts retained)");
        break;
    case GASpatialPreviewPoseStatus::Failed:
        status = tr("Failed");
        break;
    case GASpatialPreviewPoseStatus::Stale:
        status = tr("Stale");
        break;
    default:
        return;
    }
    QString message = tr("%1 — %2 of %3 samples published").arg(status).arg(state.published).arg(state.planned);
    const auto error = spatialPreviewError();
    if (!error.isEmpty())
        message += QStringLiteral(" — ") + error;
    const auto operandError = impl_->preview->operandDisplayError();
    if (!operandError.empty())
        message += tr(" — Operand display unavailable: %1").arg(QString::fromStdString(operandError));
    statusBar()->showMessage(message);
}

void geomart::GeometryArtistMain::refreshSpatialFrame()
{
    if (!impl_ || !impl_->preview || !impl_->viewport)
        return;
    auto view = impl_->preview->workflowView(impl_->step);
    auto& frame = view.frame;
    const bool resultView = impl_->step == GASpatialWorkflowStep::MachinedStock;
    if (!resultView && view.bounds && !frame.meshes.empty())
    {
        const auto& geometry = frame.meshes.front().geometry;
        if (geometry != impl_->framedInput.lock())
        {
            (void)impl_->inputCamera.setBounds(view.bounds->min, view.bounds->max, true);
            impl_->framedInput = geometry;
        }
    }
    if (const auto matrix = spatialCameraMatrix())
    {
        // Validate the display narrowing; exact geometry never sees this matrix.
        if (!std::all_of(matrix->begin(), matrix->end(),
                         [](double value)
                         {
                             return std::isfinite(value) && std::abs(value) <= std::numeric_limits<float>::max();
                         }))
        {
            statusBar()->showMessage(tr("Camera matrix exceeds display precision."));
            return;
        }
        std::transform(matrix->begin(), matrix->end(), frame.viewProjection.elements.begin(),
                       [](double value)
                       {
                           return static_cast<float>(value);
                       });
    }
    for (auto& draw : frame.meshes)
    {
        draw.wireframe = ui_->actionWireFrame->isChecked();
        draw.showNormals = ui_->actionShowNormals->isChecked();
        draw.normalColors = ui_->actionShowNormalMap->isChecked();
    }
    if (resultView && impl_->showOperand && impl_->showOperand->isChecked())
        if (const auto operand = impl_->preview->operandDisplay())
            gaAppendSpatialOperand(frame, *operand);
    if (frame.meshes.empty())
    {
        QString message;
        switch (impl_->step)
        {
        case GASpatialWorkflowStep::Stock: message = tr("No initial stock loaded."); break;
        case GASpatialWorkflowStep::Cutter: message = tr("No cutter available."); break;
        case GASpatialWorkflowStep::Toolpath: message = tr("No toolpath available."); break;
        case GASpatialWorkflowStep::MachinedStock: message = tr("No stock to display."); break;
        }
        impl_->emptyStep->setText(view.error.empty() ? message : QString::fromStdString(view.error));
        impl_->emptyStep->adjustSize();
    }
    impl_->emptyStep->setVisible(frame.meshes.empty());
    impl_->viewport->setFrame(std::move(frame));
}

std::optional<std::array<float, 16>> geomart::GeometryArtistMain::spatialOperandModel() const
{
    if (impl_->step == GASpatialWorkflowStep::MachinedStock && impl_->showOperand && impl_->showOperand->isChecked())
        if (const auto operand = impl_->preview->operandDisplay())
            return operand->model.elements;
    return std::nullopt;
}

bool geomart::GeometryArtistMain::spatialPreviewPending() const
{
    return impl_->repair->pending() || impl_->helical->pending() || impl_->meshExport->pending() ||
           impl_->preview->pending() || impl_->sphereDemo->active() || impl_->bunnyDemo->active() ||
           impl_->randomDemo->active() || impl_->replayDemo->active();
}
std::size_t geomart::GeometryArtistMain::displayedMeshCount() const
{
    return impl_->preview->workflowView(impl_->step).frame.meshes.size();
}
QString geomart::GeometryArtistMain::spatialPreviewError() const
{
    const auto error = impl_->preview->error();
    return error.empty() ? impl_->viewport->renderingError() : QString::fromStdString(error);
}

bool geomart::GeometryArtistMain::applySpatialViewCommand(const GAViewCommand& command)
{
    if (impl_->activeCamera().execute(command) != GAViewStatus::Success)
        return false;
    refreshSpatialFrame(); // Display-only; no domain poll/request/export.
    return true;
}
std::optional<std::array<double, 16>> geomart::GeometryArtistMain::spatialCameraMatrix() const
{
    if (!impl_->viewport)
        return {};
    return impl_->activeCamera().viewProjection({static_cast<std::uint32_t>(std::max(1, impl_->viewport->width())),
                                         static_cast<std::uint32_t>(std::max(1, impl_->viewport->height())),
                                         static_cast<float>(impl_->viewport->devicePixelRatioF())});
}
bool geomart::GeometryArtistMain::eventFilter(QObject* watched, QEvent* event)
{
    if (impl_ && !impl_->closing->load() && watched == impl_->viewport)
    {
        switch (event->type())
        {
        case QEvent::KeyPress:
        {
            const auto* key = static_cast<QKeyEvent*>(event);
            if (key->key() == Qt::Key_F && key->modifiers() == Qt::NoModifier)
                return applySpatialViewCommand({GAViewCommandType::FitAll});
            break;
        }
        case QEvent::Resize:
            refreshSpatialFrame();
            break;
        case QEvent::WindowDeactivate:
        case QEvent::FocusOut:
        case QEvent::Hide:
        case QEvent::UngrabMouse:
            impl_->dragButton = Qt::NoButton;
            break;
        case QEvent::MouseButtonPress:
        {
            const auto* mouse = static_cast<QMouseEvent*>(event);
            if (mouse->button() != Qt::LeftButton && mouse->button() != Qt::MiddleButton)
                break;
            impl_->viewport->setFocus(Qt::MouseFocusReason);
            impl_->dragButton = mouse->button();
            impl_->dragPosition = mouse->position();
            impl_->panDrag = impl_->panTool->isChecked() || mouse->button() == Qt::MiddleButton ||
                             mouse->modifiers().testFlag(Qt::ShiftModifier);
            return true;
        }
        case QEvent::MouseMove:
        {
            const auto* mouse = static_cast<QMouseEvent*>(event);
            if (impl_->dragButton == Qt::NoButton)
                break;
            if (!mouse->buttons().testFlag(impl_->dragButton))
            {
                impl_->dragButton = Qt::NoButton;
                break;
            }
            const auto delta = mouse->position() - impl_->dragPosition;
            impl_->dragPosition = mouse->position();
            const double side = std::max(1, std::min(impl_->viewport->width(), impl_->viewport->height()));
            (void)applySpatialViewCommand({impl_->panDrag ? GAViewCommandType::Pan : GAViewCommandType::Orbit,
                                           delta.x() / side, delta.y() / side});
            return true;
        }
        case QEvent::MouseButtonRelease:
            if (static_cast<QMouseEvent*>(event)->button() == impl_->dragButton)
            {
                impl_->dragButton = Qt::NoButton;
                return true;
            }
            break;
        case QEvent::Wheel:
        {
            const auto* wheel = static_cast<QWheelEvent*>(event);
            constexpr double AngleUnitsPerStep = 120.0, PixelUnitsPerStep = 40.0;
            // Qt already applies system scroll direction. Do not invert it a second time.
            const double steps = !wheel->pixelDelta().isNull() ? wheel->pixelDelta().y() / PixelUnitsPerStep
                                                               : wheel->angleDelta().y() / AngleUnitsPerStep;
            if (steps == 0)
                break;
            return applySpatialViewCommand({GAViewCommandType::Zoom, 0, 0, steps});
        }
        default:
            break;
        }
    }
    return QMainWindow::eventFilter(watched, event);
}
#endif
