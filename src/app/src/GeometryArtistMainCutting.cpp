#include "GeometryArtistMainPrivate.h"
#include "main_window/ui_geometry_artist_main.h"
#ifdef GA_APP_SPATIAL_PREVIEW
#include "GAQtPoseCutDialog.h"
#include "GAQtSpatialPlacementDialog.h"
#endif

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QInputDialog>
#include <QLabel>
#include <QSignalBlocker>
#include <cmath>
#include <QListWidget>
#include <QProgressBar>
#include <QStatusBar>

#ifdef GA_APP_SPATIAL_PREVIEW
void geomart::GeometryArtistMain::addPlacementActions()
{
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
}

void geomart::GeometryArtistMain::addPoseCutAction()
{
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
}

void geomart::GeometryArtistMain::connectCuttingActions()
{
    connect(ui_->actionChangeTarget, &QAction::triggered, this, [this] { (void)previewSelectedMesh(); });
    impl_->keyboardCut = new QAction(tr("Keyboard cutting..."), this);
    impl_->keyboardCut->setObjectName("actionKeyboardCut");
    impl_->keyboardCut->setCheckable(true);
    ui_->menuEdit->addAction(impl_->keyboardCut);
    connect(impl_->keyboardCut, &QAction::triggered, this,
            [this](bool enabled)
            {
                if (!enabled)
                {
                    (void)setKeyboardCutEnabled(false);
                    return;
                }
                QDialog dialog(this);
                dialog.setObjectName("keyboardCutDialog");
                dialog.setWindowTitle(tr("Keyboard cutting"));
                QFormLayout layout(&dialog);
                QComboBox mode;
                mode.setObjectName("keyboardCutMode");
                mode.addItems({tr("Convex translation sweep (default)"), tr("Endpoint cuts")});
                layout.addRow(tr("Operation"), &mode);
                QLabel note(
                    tr("Sweeps require a convex tool. Endpoint cuts remove material at each final pose.\n"
                       "Motion starts at the mesh origin. W/S: +/-Y, A/D: -/+X, Q/E: +/-Z."));
                note.setWordWrap(true);
                layout.addRow(&note);
                constexpr double MinimumJogStep = 0.000001, MaximumJogStep = 1000000;
                QDoubleSpinBox step;
                step.setObjectName("keyboardCutStep");
                step.setDecimals(6);
                step.setRange(MinimumJogStep, MaximumJogStep);
                step.setValue(DefaultKeyboardCutStep);
                layout.addRow(tr("Step in mesh units"), &step);
                QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
                layout.addRow(&buttons);
                connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
                connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
                if (dialog.exec() != QDialog::Accepted ||
                    !setKeyboardCutEnabled(true, step.value(),
                                           mode.currentIndex() == 0 ? KeyboardCutMode::ConvexSweep
                                                                    : KeyboardCutMode::EndpointCut))
                    (void)setKeyboardCutEnabled(false);
            });
    connect(ui_->actionReset, &QAction::triggered, this,
            [this]
            {
                (void)setKeyboardCutEnabled(false);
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
}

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

bool geomart::GeometryArtistMain::setKeyboardCutEnabled(bool enabled, double step, KeyboardCutMode mode)
{
    if (!enabled)
    {
        impl_->jogInput->disable();
        if (impl_->keyboardCut)
        {
            const QSignalBlocker blocked(impl_->keyboardCut);
            impl_->keyboardCut->setChecked(false);
        }
        return true;
    }
    if ((mode != KeyboardCutMode::ConvexSweep && mode != KeyboardCutMode::EndpointCut) || !std::isfinite(step) ||
        step <= 0 || spatialPreviewPending())
        return false;
    impl_->jog->poll();
    auto* item = impl_->importedMeshes->currentItem();
    if (!item)
        return false;
    const auto artifact = static_cast<GAArtifactId>(item->data(Qt::UserRole).toULongLong());
    if (!impl_->jog->bind(impl_->data.access(impl_->artifacts.dataHandle(artifact)),
                          mode == KeyboardCutMode::ConvexSweep ? GASpatialJogMode::ConvexSweep
                                                               : GASpatialJogMode::EndpointCut))
        return false;
    (void)impl_->jogInput->enable(step);
    if (impl_->keyboardCut)
    {
        const QSignalBlocker blocked(impl_->keyboardCut);
        impl_->keyboardCut->setChecked(true);
    }
    statusBar()->showMessage(tr("Keyboard cutting enabled from mesh origin; focus viewport and hold W/A/S/D/Q/E."));
    return true;
}
bool geomart::GeometryArtistMain::keyboardCutEnabled() const
{
    return impl_->jogInput->enabled();
}
std::optional<std::array<double, 3>> geomart::GeometryArtistMain::spatialJogPosition() const
{
    if (impl_->jog->available())
    {
        const auto p = impl_->jog->pose().translation;
        return std::array<double, 3>{p.x, p.y, p.z};
    }
    return {};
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

std::size_t geomart::GeometryArtistMain::publishedPoseCount() const
{
    return impl_->preview->poseState().published;
}
#endif
