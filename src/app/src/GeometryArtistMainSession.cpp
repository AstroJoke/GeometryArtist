#include "GeometryArtistMainPrivate.h"
#ifdef GA_APP_SPATIAL_PREVIEW
#include "GACgalMeshInputRepairer.h"
#include "GACgalSpatialGeometryAdapter.h"
#include "GACgalSpatialMotionAdapter.h"
#include "GAQtRhiRenderWindow.h"
#endif

#include <QAction>
#include <QListWidget>
#include <QProgressBar>
#include <QScopeGuard>
#include <QStatusBar>
#include <algorithm>
#include <stdexcept>

#ifdef GA_APP_SPATIAL_PREVIEW
void geomart::GeometryArtistMain::initializePreviewSessions()
{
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
    impl_->jog = std::make_unique<GASpatialJogSession>(*impl_->preview);
    impl_->jogInput = std::make_unique<GAQtSpatialJogInput>(
        this, impl_->viewport, impl_->primaryWindow,
        [this]
        {
            return !spatialPreviewPending();
        },
        [this](ga::coordinates::Vector3 offset)
        {
            try
            {
                const bool accepted = impl_->jog->translate(offset);
                if (accepted)
                {
                    impl_->poseProgress->hide();
                }
                else
                {
                    (void)setKeyboardCutEnabled(false);
                    statusBar()->showMessage(
                        tr("Keyboard cut stopped: %1").arg(QString::fromStdString(impl_->jog->error())));
                }
                return accepted;
            }
            catch (const std::exception& error)
            {
                (void)setKeyboardCutEnabled(false);
                statusBar()->showMessage(QString::fromUtf8(error.what()));
                return false;
            }
        });
    connect(impl_->importedMeshes, &QListWidget::currentRowChanged, this,
            [this]
            {
                (void)setKeyboardCutEnabled(false);
            });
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
        if (impl_->repair->pending() || impl_->helical->pending())
        {
            publishMeshJobs();
            return;
        }
        if (impl_->preview->poll())
        {
            if (const auto bounds = impl_->preview->bounds())
                (void)impl_->camera.setBounds(bounds->min, bounds->max, impl_->fitNextPublication);
            impl_->fitNextPublication = false;
            refreshSpatialFrame();
        }
        impl_->jog->poll();
        if (!impl_->jog->available() && impl_->jogInput->enabled())
            (void)setKeyboardCutEnabled(false);
        if (!impl_->preview->pending())
            impl_->fitNextPublication = false;
        if (!advanceDemos())
            return;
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

bool geomart::GeometryArtistMain::advanceDemos()
{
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
            return false;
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
        return false;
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
            return false;
        }
    }
    const bool demoWasActive = impl_->sphereDemo->active();
    impl_->sphereDemo->advance();
    if (impl_->sphereDemo->cutting())
        impl_->poseProgress->show();
    else if (demoWasActive && !impl_->sphereDemo->error().empty())
    {
        statusBar()->showMessage(QString::fromStdString(impl_->sphereDemo->error()));
        return false;
    }
    return true;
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

bool geomart::GeometryArtistMain::spatialPreviewPending() const
{
    return impl_->repair->pending() || impl_->helical->pending() || impl_->meshExport->pending() ||
           impl_->preview->pending() || impl_->sphereDemo->active() || impl_->bunnyDemo->active() ||
           impl_->randomDemo->active() || impl_->replayDemo->active();
}

QString geomart::GeometryArtistMain::spatialPreviewError() const
{
    const auto error = impl_->preview->error();
    return error.empty() ? impl_->primaryWindow->renderingError() : QString::fromStdString(error);
}
#endif
