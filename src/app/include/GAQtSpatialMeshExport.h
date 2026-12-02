#pragma once
#ifdef GA_APP_SPATIAL_PREVIEW
#include "GATaskQueue.h"
#include "GASpatialOperandSnapshot.h"

#include <functional>

#include <QString>
class GAFileIOService;

// An accepted file write completes before the file service and its plugin are released.
class GAQtSpatialMeshExport
{
public:
    GAQtSpatialMeshExport(GAFileIOService& files, ga::session::Wakeup wakeup,
                          std::shared_ptr<const IGASpatialMotionBackend> motion,
                          std::shared_ptr<const IGASpatialGeometryBackend> geometry);
    bool start(GASpatialMeshSnapshot snapshot, QString path, bool unite);
    bool startRepairedUnion(GASpatialMeshSnapshot snapshot, QString path,
                            std::shared_ptr<const IGAMeshInputRepairer> repairer, GAMeshInputRepairOptions options);
    bool startOperand(GASpatialOperandSnapshot snapshot, QString path);
    bool poll();
    bool pending() const;
    QString error() const;

private:
    bool startPrepared(std::function<std::unique_ptr<GAMeshDataObject>()> prepare, QString path);
    GAFileIOService& files_;
    std::shared_ptr<const IGASpatialMotionBackend> motion_;
    std::shared_ptr<const IGASpatialGeometryBackend> geometry_;
    QString error_;
    ga::session::TaskQueue session_;
};
#endif
