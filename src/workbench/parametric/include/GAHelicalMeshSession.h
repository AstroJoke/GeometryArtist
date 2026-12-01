#pragma once
#include "GAHelicalMesh.h"
#include "GAMeshDataObject.h"
#include "GATaskQueue.h"
#include "IGASpatialGeometryBackend.h"

#include <stop_token>

struct GAHelicalMeshRequest
{
    std::vector<ga::parametric::ProfilePoint> profile;
    ga::parametric::HelicalParameters parameters;
    double axialOffset = 0;
};
struct GAHelicalMeshReport
{
    std::size_t vertices = 0, triangles = 0, segments = 0;
    double railChordErrorBound = 0, generationMs = 0, validationMs = 0;
};
// Owner-thread coordinator; private workers generate neutral data and validate through a backend.
// Only a successfully joined job can yield a mesh; no mutable native geometry escapes to the GUI.
class GAHelicalMeshSession final
{
public:
    explicit GAHelicalMeshSession(std::shared_ptr<const IGASpatialGeometryBackend> backend,
                                  ga::session::Wakeup wakeup = {});
    ~GAHelicalMeshSession();
    bool start(GAHelicalMeshRequest request);
    bool poll();
    void wait(); // Never in GUI events.
    // Discard publication; generator/CGAL calls finish privately before draining.
    void cancel();
    bool pending() const;
    std::unique_ptr<GAMeshDataObject> takeMesh();
    const GAHelicalMeshReport& report() const;
    const std::string& error() const;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};
