#pragma once
#ifdef GA_APP_SPATIAL_PREVIEW
#include "GATaskQueue.h"
#include "GASpatialMeshSnapshot.h"

#include <QString>
class GAFileIOService;

// An accepted file write completes before the file service and its plugin are released.
class GAQtSpatialMeshExport
{
public:
    GAQtSpatialMeshExport(GAFileIOService& files, ga::session::Wakeup wakeup);
    bool start(GASpatialMeshSnapshot snapshot, QString path);
    bool poll();
    bool pending() const;
    QString error() const;

private:
    GAFileIOService& files_;
    QString error_;
    ga::session::TaskQueue session_;
};
#endif
