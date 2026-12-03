#include "GAQtSpatialMeshExport.h"
#ifdef GA_APP_SPATIAL_PREVIEW
#include "GAArtifactStore.h"
#include "GADataStore.h"
#include "GAFileIOService.h"
#include "GAFileUseCases.h"

#include <QFileInfo>
#include <stdexcept>

GAQtSpatialMeshExport::GAQtSpatialMeshExport(GAFileIOService& files, ga::session::Wakeup wakeup,
                                         std::shared_ptr<const IGASpatialMotionBackend> motion,
                                         std::shared_ptr<const IGASpatialGeometryBackend> geometry)
    : files_(files)
    , motion_(std::move(motion))
    , geometry_(std::move(geometry))
    , session_({}, std::move(wakeup))
{
    if (!motion_ || !geometry_)
        throw std::invalid_argument("Operand export requires placement and geometry backends");
}
bool GAQtSpatialMeshExport::start(GASpatialMeshSnapshot snapshot, QString path, bool unite)
{
    return startPrepared(
        [snapshot = std::move(snapshot), geometry = geometry_, unite]
        {
            return unite ? snapshot.buildUnion(*geometry) : snapshot.build();
        },
        std::move(path));
}
bool GAQtSpatialMeshExport::startRepairedUnion(GASpatialMeshSnapshot snapshot, QString path,
                                              std::shared_ptr<const IGAMeshInputRepairer> repairer,
                                              GAMeshInputRepairOptions options)
{
    if (!repairer)
    {
        error_ = "Repaired export requires a mesh repair backend";
        return false;
    }
    return startPrepared(
        [snapshot = std::move(snapshot), geometry = geometry_, repairer = std::move(repairer), options]
        {
            return snapshot.buildUnion(*geometry, {}, repairer.get(), options);
        },
        std::move(path));
}
bool GAQtSpatialMeshExport::startOperand(GASpatialOperandSnapshot snapshot, QString path)
{
    return startPrepared(
        [snapshot = std::move(snapshot), motion = motion_, geometry = geometry_]
        {
            return snapshot.buildExportMesh(*motion, *geometry);
        },
        std::move(path));
}
bool GAQtSpatialMeshExport::startPrepared(std::function<std::unique_ptr<GAMeshDataObject>()> prepare, QString path)
{
    if (pending())
        return false;
    if (path.isEmpty() || QFileInfo(path).suffix().compare("off", Qt::CaseInsensitive) != 0)
    {
        error_ = "Mesh export requires an .off path";
        return false;
    }
    ga::session::Operation operation;
    // Private stores avoid publishing file-only artifacts into the live document.
    operation.compute = [prepare = std::move(prepare), path = std::move(path), files = &files_]
    {
        GADataStore data;
        GAArtifactStore artifacts;
        auto resultMesh = prepare();
        if (resultMesh->empty())
            throw std::runtime_error("Result is empty; the file plugin requires a non-empty mesh");
        const auto mesh = data.registe(std::move(resultMesh));
        const auto artifact =
            artifacts.create(GAArtifactType::Mesh, "Spatial result", "application/x-geometry-artist-data", mesh);
        GAExportUseCase exporter(*files, data, artifacts);
        const auto bytes = path.toUtf8();
        const auto result = exporter.execute(artifact, bytes.constData(), "mesh.off", false);
        if (result.status != GAFileStatus::Success)
            throw std::runtime_error(result.message ? result.message : "Spatial mesh export failed");
    };
    operation.complete = [this](const ga::session::StepCompletion& completion)
    {
        if (completion.error)
        {
            try
            {
                std::rethrow_exception(completion.error);
            }
            catch (const std::exception& e)
            {
                error_ = QString::fromUtf8(e.what());
            }
            catch (...)
            {
                error_ = "Unknown spatial mesh export failure";
            }
        }
    };
    if (!session_.submit(std::move(operation)))
        return false;
    error_.clear();
    session_.poll(); // Launch now so closing the window also drains a just-accepted export.
    return error_.isEmpty();
}
bool GAQtSpatialMeshExport::poll()
{
    return session_.poll();
}
bool GAQtSpatialMeshExport::pending() const
{
    return session_.pending();
}
QString GAQtSpatialMeshExport::error() const
{
    return error_;
}
#endif
