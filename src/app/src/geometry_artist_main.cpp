#include "GeometryArtistMainPrivate.h"
#include "main_window/ui_geometry_artist_main.h"
#ifdef GA_APP_SPATIAL_PREVIEW
#include "GAQtDemoActions.h"
#include "GAQtRhiMeshWidget.h"
#endif

#include <QActionGroup>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QKeySequence>
#include <QMenuBar>
#include <QStringList>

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
} // namespace
#endif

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
    createWorkspace();
#ifdef GA_APP_SPATIAL_PREVIEW
    initializePreviewSessions();
#endif
    configureMenuBar();
    connectActions();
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

void geomart::GeometryArtistMain::configureMenuBar()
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

void geomart::GeometryArtistMain::connectActions()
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
    addDisplayActions();
    addPlacementActions();
    addMeshActions();
    addReportActions();
    addPoseCutAction();
    addDemoMenuActions(*this, *ui_->menuFile, *ui_->menuEdit);
    addRandomReplayExportAction();
    addCameraActions();
    connectCuttingActions();
#else
    ui_->actionGouraudShading->setChecked(true);
    ui_->actionChangeTarget->setEnabled(false);
    ui_->actionReset->setEnabled(false);
    ui_->actionDoboolean->setEnabled(false);
    ui_->actionSubdivideMesh->setEnabled(false);
#endif
}
