#pragma once
#include "GATaskQueue.h"
#include "IGAMeshInputRepairer.h"

// Owner-thread coordinator. Worker borrows immutable input and produces private output.
class GAMeshRepairSession
{
public:
    explicit GAMeshRepairSession(std::shared_ptr<const IGAMeshInputRepairer> backend, ga::session::Wakeup wakeup = {});
    ~GAMeshRepairSession();
    GAMeshRepairSession(const GAMeshRepairSession&) = delete;
    GAMeshRepairSession& operator=(const GAMeshRepairSession&) = delete;
    bool start(std::shared_ptr<const GADataObject> input, GAMeshInputRepairOptions options = {});
    bool poll();
    void wait(); // Not for GUI handlers.
    void cancel();
    bool pending() const;
    std::unique_ptr<GAMeshDataObject> takeMesh();
    const GAMeshInputRepairReport& report() const;
    GAGeometryStatus status() const;
    const std::string& error() const;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};
