#include "GeometryArtistMainPrivate.h"
#include "main_window/ui_geometry_artist_main.h"
#ifdef GA_APP_MESH_IMPORT
#include "GAFileCodec.h"
#include "GAMeshDataObject.h"
#endif
#ifdef GA_APP_SPATIAL_PREVIEW
#include "GAQtHelicalMeshDialog.h"
#include "GAQtMeshRepairDialog.h"
#include "GACgalMeshInputRepairer.h"
#endif

#include <QApplication>
#include <QFileDialog>
#include <QFileInfo>
#include <QListWidget>
#include <QProgressBar>
#include <QMessageBox>
#include <QScopeGuard>
#include <QStatusBar>
#include <QStringList>
#include <QVariant>
#include <stdexcept>

#ifdef GA_APP_MESH_IMPORT
namespace
{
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
void geomart::GeometryArtistMain::Impl::publishMesh(std::unique_ptr<GAMeshDataObject> mesh, const char* name,
                                                   const QString& summary, const QString& tooltip)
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

void geomart::GeometryArtistMain::addMeshActions()
{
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
}

void geomart::GeometryArtistMain::publishMeshJobs()
{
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
#endif
