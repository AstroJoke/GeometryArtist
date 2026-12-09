#include "GeometryArtistMainPrivate.h"
#include "main_window/ui_geometry_artist_main.h"
#ifdef GA_APP_SPATIAL_PREVIEW
#include "GASpatialPoseReportWriter.h"
#endif

#include <QFileDialog>
#include <QFileInfo>
#include <QDir>
#include <QSaveFile>
#include <QProgressBar>
#include <QStatusBar>
#include <stdexcept>

#ifdef GA_APP_SPATIAL_PREVIEW
void geomart::GeometryArtistMain::addReportActions()
{
    auto* inputReport = new QAction(tr("Export keyboard input diagnostics..."), this);
    inputReport->setObjectName("actionExportKeyboardInputReport");
    ui_->menuFile->addAction(inputReport);
    connect(inputReport, &QAction::triggered, this,
            [this]
            {
                if (!impl_->jogInput->hasRecording())
                {
                    statusBar()->showMessage(tr("Enable keyboard cutting before exporting input statistics."));
                    return;
                }
                QFileDialog dialog(this, tr("Export keyboard input diagnostics"));
                dialog.setAcceptMode(QFileDialog::AcceptSave);
                dialog.setNameFilter(tr("JSON report (*.json)"));
                dialog.setDefaultSuffix("json");
                dialog.selectFile("keyboard-input");
                if (dialog.exec() == QDialog::Accepted && !dialog.selectedFiles().isEmpty())
                    (void)exportKeyboardInputReport(dialog.selectedFiles().front());
            });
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
                const auto path = reportPath(tr("Export pose report"), "pose-report", true);
                if (!path.isEmpty())
                    (void)exportPoseReport(path);
            });
}

void geomart::GeometryArtistMain::addRandomReplayExportAction()
{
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

bool geomart::GeometryArtistMain::runDemoReplay(const QString& path, const QString& legacyPoses,
                                            GALegacyPoseReplayMode mode)
{
    if (path.isEmpty() || spatialPreviewPending())
        return false;
    if (!impl_->replayWorkflow.startFile(QFileInfo(path).filesystemFilePath(), *impl_->replayDemo,
                                         QFileInfo(legacyPoses).filesystemFilePath(), mode))
        return false;
    impl_->lastDemo = impl_->replayDemo.get();
    impl_->fitNextPublication = false;
    impl_->poseProgress->hide();
    statusBar()->showMessage(tr("Loading demo replay in the background..."));
    return true;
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

QString geomart::GeometryArtistMain::reportPath(const QString& title, const QString& suggestedName, bool includeSlowSteps)
{
    QFileDialog dialog(this, title);
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    QStringList filters{tr("JSON report (*.json)"), tr("Markdown report (*.md)")};
    if (includeSlowSteps)
        filters.append(tr("Slow steps CSV (*.csv)"));
    dialog.setNameFilters(filters);
    dialog.setDefaultSuffix("json");
    dialog.selectFile(suggestedName);
    connect(&dialog, &QFileDialog::filterSelected, &dialog, [&dialog](const QString& filter)
    {
        dialog.setDefaultSuffix(filter.contains("*.csv") ? "csv" : filter.contains("*.md") ? "md" : "json");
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
        throw std::invalid_argument("Unsupported report extension");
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

bool geomart::GeometryArtistMain::exportKeyboardInputReport(const QString& path)
{
    if (path.isEmpty() || !impl_->jogInput->hasRecording())
        return false;
    if (QFileInfo(path).suffix().compare("json", Qt::CaseInsensitive) != 0)
    {
        statusBar()->showMessage(tr("Keyboard input reports require a .json extension."));
        return false;
    }
    // The GUI thread owns the counters and can export them while a cut is pending.
    const auto bytes = impl_->jogInput->reportJson();
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
    {
        statusBar()->showMessage(tr("Input report save failed: %1").arg(file.errorString()));
        return false;
    }
    statusBar()->showMessage(tr("Saved keyboard input counters: %1").arg(path));
    return true;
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
        if (QFileInfo(path).suffix().compare("csv", Qt::CaseInsensitive) == 0)
            writeReport(path, gaPoseReportCsv(state));
        else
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
#endif
