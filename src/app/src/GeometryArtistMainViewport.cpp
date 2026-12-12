#include "GeometryArtistMainPrivate.h"
#include "main_window/ui_geometry_artist_main.h"
#ifdef GA_APP_SPATIAL_PREVIEW
#include "GAQtWorkflowSidebar.h"
#include "GAQtRhiRenderWindow.h"
#endif

#include <QActionGroup>
#include <QLabel>
#include <QListWidget>
#include <QSplitter>
#include <QStatusBar>
#include <QToolBar>
#include <QToolButton>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QWheelEvent>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <limits>

void geomart::GeometryArtistMain::createWorkspace()
{
#if defined(GA_APP_MESH_IMPORT) && !defined(GA_APP_SPATIAL_PREVIEW)
    impl_->importedMeshes = new QListWidget(this);
    impl_->importedMeshes->setObjectName("importedMeshList");
    auto* note =
        new QLabel(tr("Imported meshes are stored in the workbench. Spatial preview is disabled in this build."), this);
    note->setWordWrap(true);
    ui_->verticalLayout->addWidget(note);
    ui_->verticalLayout->addWidget(impl_->importedMeshes);
#endif
#ifdef GA_APP_SPATIAL_PREVIEW
    constexpr int SidebarWidth = 192;
    constexpr int ViewportMinimumHeight = 280;
#ifdef Q_OS_MACOS
    constexpr auto PrimaryBackend = GARenderBackend::Metal;
#else
    constexpr auto PrimaryBackend = GARenderBackend::OpenGL;
#endif
#ifdef GA_TEST_CAPTURE_PREVIEW
    constexpr bool CaptureFrames = true;
#else
    constexpr bool CaptureFrames = false;
#endif
    auto* native = new GAQtRhiRenderWindow(PrimaryBackend, CaptureFrames);
    native->setObjectName("spatialPreviewRenderWindow");
    constexpr float PreviewAmbient = .2f;
    constexpr float PreviewDiffuse = .8f;
    native->setShading(GARenderShading::DirectionalLambert, {{0, 0, 1}, PreviewAmbient, PreviewDiffuse});
    ga::render::MeshBatchPolicy batches;
    batches.enabled = true;
    native->setBatchPolicy(batches);
    impl_->primaryWindow = native;
    impl_->viewport = QWidget::createWindowContainer(native);
    auto* workspace = new QSplitter(Qt::Horizontal, this);
    workspace->setObjectName("spatialWorkspace");
    workspace->setChildrenCollapsible(false);
    auto* sidebar = new GAQtWorkflowSidebar(impl_->step, ui_->actionChangeTarget, workspace);
    impl_->importedMeshes = sidebar->importedMeshes();
    connect(sidebar, &GAQtWorkflowSidebar::stepSelected, this, [this](GASpatialWorkflowStep step)
    {
        if (impl_->step == step)
            return;
        impl_->step = step;
        impl_->framedInput.reset();
        refreshSpatialFrame();
    });
    workspace->addWidget(sidebar);
    auto* viewPanel = new QWidget(workspace);
    auto* viewLayout = new QVBoxLayout(viewPanel);
    viewLayout->setContentsMargins(0, 0, 0, 0);
    viewLayout->setSpacing(0);
    impl_->emptyStep = new QLabel(viewPanel);
    impl_->emptyStep->setObjectName("workflowEmptyState");
    viewLayout->addWidget(impl_->emptyStep);
    viewLayout->addWidget(impl_->viewport, 1);
    workspace->addWidget(viewPanel);
    workspace->setStretchFactor(0, 0);
    workspace->setStretchFactor(1, 1);
    workspace->setSizes({SidebarWidth, width() - SidebarWidth});
    ui_->verticalLayout_2->setContentsMargins(0, 0, 0, 0);
    ui_->verticalLayout->addWidget(workspace);
    impl_->viewport->setObjectName("spatialPreviewViewport");
    impl_->viewport->setMinimumHeight(ViewportMinimumHeight);
    impl_->viewport->setFocusPolicy(Qt::StrongFocus);
    impl_->viewport->installEventFilter(this);
    impl_->viewport->setToolTip(tr("Drag with the selected camera tool. Shift-drag or middle-drag to pan, scroll to zoom, F to fit."));
    native->installEventFilter(this);
    native->setErrorHandler([this](const QString& error) { statusBar()->showMessage(error); });
#endif
}

#ifdef GA_APP_SPATIAL_PREVIEW
void geomart::GeometryArtistMain::addDisplayActions()
{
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
}

void geomart::GeometryArtistMain::addCameraActions()
{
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
    }
    impl_->emptyStep->setVisible(frame.meshes.empty());
    impl_->primaryWindow->setFrame(std::move(frame));
}

std::optional<std::array<float, 16>> geomart::GeometryArtistMain::spatialOperandModel() const
{
    if (impl_->step == GASpatialWorkflowStep::MachinedStock && impl_->showOperand && impl_->showOperand->isChecked())
        if (const auto operand = impl_->preview->operandDisplay())
            return operand->model.elements;
    return std::nullopt;
}

std::size_t geomart::GeometryArtistMain::displayedMeshCount() const
{
    return impl_->preview->workflowView(impl_->step).frame.meshes.size();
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
    if (impl_ && !impl_->closing->load() && (watched == impl_->viewport || watched == impl_->primaryWindow))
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
            if (watched == impl_->viewport)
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
