#include "GACgalGeometryTestMeshes.h"
#include "GACgalSpatialGeometryAdapter.h"
#include "GAHelicalMeshSession.h"
#include "GASpatialPreviewSession.h"

#include <future>
#include <iostream>
using namespace ga::cgal_test;
int main()
{
    try
    {
        auto backend = std::make_shared<GACgalSpatialGeometryAdapter>();
        GAHelicalMeshSession generator(backend);
        GAHelicalMeshRequest request;
        request.profile = {{0, -.03}, {.05, 0}, {0, .03}};
        request.parameters.radius = .35;
        request.parameters.lead = .2;
        request.parameters.turns = 1;
        request.parameters.segmentsPerTurn = 16;
        request.parameters.maxRailChordError = 0;
        request.axialOffset = -.1;
        const auto drainGeneration = [&]
        {
            while (generator.pending())
            {
                generator.poll();
                generator.wait();
            }
        };
        require(generator.start(request), "Start helix");
        drainGeneration();
        auto mesh = generator.takeMesh();
        require(mesh && generator.error().empty(), "Real validation rejected helix");
        const auto volume = signedVolume(*mesh);
        require(volume > 0 && volume < 1, "Invalid helical winding/volume");
        GASpatialPreviewSession preview(backend);
        const auto drain = [&]
        {
            while (preview.pending())
            {
                preview.poll();
                preview.wait();
            }
        };
        require(preview.load(cube(-1, 1)), "Load stock");
        drain();
        require(preview.subdivide(1), "Partition stock");
        drain();
        std::shared_ptr<const GADataObject> operand = std::move(mesh);
        require(preview.subtract(operand), "Submit helix difference");
        drain();
        require(preview.error().empty(), "Helix difference failed");
        const auto snapshot = preview.captureMesh();
        auto result = std::async(std::launch::async,
                                 [snapshot]
                                 {
                                     return snapshot.build();
                                 })
                          .get();
        require(std::abs(signedVolume(*result) - (8 - volume)) < VolumeTolerance, "Helix Boolean volume mismatch");
        request.parameters.hand = ga::parametric::HelixHand::Left;
        require(generator.start(request), "Left helix start");
        drainGeneration();
        auto left = generator.takeMesh();
        require(left && std::abs(signedVolume(*left) - volume) < VolumeTolerance, "Left helix winding/volume");
        request.parameters.lead = .01;
        request.parameters.turns = 2;
        require(generator.start(request), "Self-intersection fixture");
        drainGeneration();
        require(!generator.takeMesh() && !generator.error().empty(), "Overlapping helix was accepted");
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
