#include "GACgalGeometryAdapter.h"
#include "GACgalGeometryTestMeshes.h"
#include "GADataStore.h"

#include <array>
#include <barrier>
#include <chrono>
#include <future>
#include <iostream>
#include <utility>
#include <vector>

using namespace ga::cgal_test;

namespace
{
std::shared_ptr<const GAMeshDataObject> exportMesh(GACgalGeometryAdapter& resource, GAGeometryHandle handle)
{
    GADataStore store;
    const auto data = resource.exportGeometry(handle, "copy", store);
    auto mesh = std::dynamic_pointer_cast<const GAMeshDataObject>(store.access(data));
    require(mesh != nullptr, "Copy export failed");
    return mesh;
}
double volume(GACgalGeometryAdapter& resource, GAGeometryHandle handle)
{
    return signedVolume(*exportMesh(resource, handle));
}

void sameSet(GACgalGeometryAdapter& resource, GAGeometryHandle a, GAGeometryHandle b)
{
    for (const auto pair : {std::pair{a, b}, std::pair{b, a}})
    {
        const auto difference = resource.apply(GABooleanOperation::Difference, pair.first, pair.second);
        require(difference.status == GAGeometryStatus::Success && exportMesh(resource, difference.output)->empty(),
                "Native copy changed exact set");
        resource.releaseGeometry(difference.output);
    }
}
void copyPolicies()
{
    GACgalGeometryAdapter source, destination;
    const auto outer = source.importGeometry(*cube(0, 4));
    const auto inner = source.importGeometry(*cube(1, 3));
    const auto island = source.importGeometry(*cube(1.5, 2.5));
    const auto hollow = source.apply(GABooleanOperation::Difference, outer, inner);
    const auto nested = source.apply(GABooleanOperation::Union, hollow.output, island);
    require(nested.status == GAGeometryStatus::Success, "Nested copy fixture failed");
    GATransform scale;
    scale.values[0] = 1.0 / 3.0;
    scale.values[5] = .7;
    require(source.transform(nested.output, scale) == GAGeometryStatus::Success, "Rational fixture transform");
    for (auto handle : {nested.output, outer})
    {
        const auto fast = destination.copyGeometryFrom(source, handle, GACgalCopyPolicy::TrustedNative);
        const auto reference = destination.copyGeometryFrom(source, handle, GACgalCopyPolicy::RebuildExactBoundary);
        require(fast.status == GAGeometryStatus::Success && reference.status == GAGeometryStatus::Success,
                "Copy policy failed");
        sameSet(destination, fast.output, reference.output);
        const auto back = source.copyGeometryFrom(destination, fast.output);
        require(back.status == GAGeometryStatus::Success, "Native round trip");
        sameSet(source, handle, back.output);
    }
    const auto before = destination.resourceCount();
    const auto invalid = destination.copyGeometryFrom(source, outer, static_cast<GACgalCopyPolicy>(255));
    require(invalid.status == GAGeometryStatus::InvalidArgument && destination.resourceCount() == before,
            "Invalid policy published a resource");
}
void oppositeCopies()
{
    GACgalGeometryAdapter a, b;
    const auto x = a.importGeometry(*cube(0, 1)), y = b.importGeometry(*cube(2, 3));
    std::barrier start(2);
    const auto copy = [&](GACgalGeometryAdapter& destination, const GACgalGeometryAdapter& source, GAGeometryHandle h)
    {
        start.arrive_and_wait();
        constexpr unsigned Iterations = 16;
        for (unsigned i = 0; i < Iterations; ++i)
        {
            const auto result = destination.copyGeometryFrom(source, h);
            require(result.status == GAGeometryStatus::Success, "Opposite copy failed");
            destination.releaseGeometry(result.output);
        }
    };
    auto first = std::async(std::launch::async,
                            [&]
                            {
                                copy(a, b, y);
                            });
    auto second = std::async(std::launch::async,
                             [&]
                             {
                                 copy(b, a, x);
                             });
    constexpr auto Timeout = std::chrono::seconds(10);
    require(first.wait_for(Timeout) == std::future_status::ready &&
                second.wait_for(Timeout) == std::future_status::ready,
            "Opposite copies deadlocked");
    first.get();
    second.get();
    require(a.resourceCount() == 1 && b.resourceCount() == 1, "Opposite copies leaked handles");
}
void concurrentLazyResults()
{
    GACgalGeometryAdapter source;
    const auto block = source.importGeometry(*cube(0, 2));
    const auto tool = source.importGeometry(*cylinder());
    GATransform offset;
    offset.values[3] = .271;
    offset.values[7] = .413;
    require(source.transform(tool, offset) == GAGeometryStatus::Success, "Lazy fixture tool placement");
    const auto cut = source.apply(GABooleanOperation::Difference, block, tool);
    require(cut.status == GAGeometryStatus::Success, "Lazy result fixture failed");
    constexpr unsigned Workers = 4, Iterations = 8;
    std::barrier start(Workers);
    std::array<std::future<void>, Workers> jobs;
    for (unsigned w = 0; w < Workers; ++w)
        jobs[w] = std::async(
            std::launch::async,
            [&, w]
            {
                GACgalGeometryAdapter worker;
                start.arrive_and_wait();
                const auto original = worker.copyGeometryFrom(source, cut.output);
                require(original.status == GAGeometryStatus::Success, "Concurrent source copy");
                for (unsigned i = 0; i < Iterations; ++i)
                {
                    const auto copy = worker.copyGeometryFrom(source, cut.output);
                    require(copy.status == GAGeometryStatus::Success, "Concurrent lazy copy");
                    sameSet(worker, copy.output, original.output);
                    GATransform translation;
                    translation.values[3] = double(w + i + 4);
                    require(worker.transform(copy.output, translation) == GAGeometryStatus::Success,
                            "Concurrent private mutation");
                    const auto overlap = worker.apply(GABooleanOperation::Intersection, copy.output, original.output);
                    require(overlap.status == GAGeometryStatus::Success && exportMesh(worker, overlap.output)->empty(),
                            "Private mutation affected another resource");
                    worker.releaseGeometry(overlap.output);
                    worker.releaseGeometry(copy.output);
                }
            });
    for (auto& job : jobs)
        job.get();
    const auto reference = source.copyGeometryFrom(source, cut.output, GACgalCopyPolicy::RebuildExactBoundary);
    require(reference.status == GAGeometryStatus::Success, "Post-concurrency reference failed");
    sameSet(source, cut.output, reference.output);
}

void copiesPreserveExactState()
{
    GACgalGeometryAdapter source({3}), destination({1});
    const auto input = source.importGeometry(*cube(0, 1.0 / 3.0));
    require(source.isValid(input), "Rational source import failed");
    const auto copy = destination.copyGeometryFrom(source, input);
    require(copy.status == GAGeometryStatus::Success && destination.isValid(copy.output) &&
                !source.isValid(copy.output),
            "Copy has wrong ownership");
    const auto roundTrip = source.copyGeometryFrom(destination, copy.output);
    require(roundTrip.status == GAGeometryStatus::Success, "Exact copy round trip failed");
    const auto diff = source.apply(GABooleanOperation::Difference, input, roundTrip.output);
    const auto reverse = source.apply(GABooleanOperation::Difference, roundTrip.output, input);
    require(diff.status == GAGeometryStatus::Success && reverse.status == GAGeometryStatus::Success &&
                volume(source, diff.output) == 0 && volume(source, reverse.output) == 0,
            "Rational geometry changed during copy");
    source.releaseGeometry(input);
    require(std::abs(volume(destination, copy.output) - 1.0 / 27.0) < VolumeTolerance,
            "Copy was re-quantized or depends on source lifetime");
    const auto self = destination.copyGeometryFrom(destination, copy.output);
    require(self.status == GAGeometryStatus::Success && self.output != copy.output, "Self copy failed");
    GATransform move;
    move.values[3] = 5;
    require(destination.transform(copy.output, move) == GAGeometryStatus::Success, "Copy mutation failed");
    const auto separate = destination.apply(GABooleanOperation::Intersection, self.output, copy.output);
    require(separate.status == GAGeometryStatus::Success && volume(destination, separate.output) == 0,
            "Copied resources alias mutable geometry");
    const auto before = destination.resourceCount();
    const auto failed = destination.copyGeometryFrom(source, input);
    require(failed.status == GAGeometryStatus::InvalidArgument && failed.output == GAInvalidGeometryHandle &&
                destination.resourceCount() == before,
            "Failed copy published a resource");
    const auto emptyCopy = destination.copyGeometryFrom(source, diff.output);
    require(emptyCopy.status == GAGeometryStatus::Success && volume(destination, emptyCopy.output) == 0,
            "Empty copy failed");
}

void independentWorkers()
{
    GACgalGeometryAdapter source;
    const auto outer = source.importGeometry(*cube(0, 4));
    const auto inner = source.importGeometry(*cube(1, 3));
    const auto hollow = source.apply(GABooleanOperation::Difference, outer, inner);
    require(hollow.status == GAGeometryStatus::Success, "Hollow copy fixture failed");
    constexpr int WorkerCount = 4;
    std::vector<std::future<double>> jobs;
    for (int i = 0; i < WorkerCount; ++i)
    {
        jobs.push_back(
            std::async(std::launch::async,
                       [&source, hollow]
                       {
                           GACgalGeometryAdapter worker;
                           const auto copy = worker.copyGeometryFrom(source, hollow.output);
                           require(copy.status == GAGeometryStatus::Success, "Worker snapshot failed");
                           const auto removed = worker.apply(GABooleanOperation::Difference, copy.output, copy.output);
                           require(removed.status == GAGeometryStatus::Success && volume(worker, removed.output) == 0,
                                   "Private worker Boolean failed");
                           return volume(worker, copy.output);
                       }));
    }
    for (auto& job : jobs)
    {
        require(std::abs(job.get() - 56) < VolumeTolerance, "Worker copy lost cavity");
    }
    require(std::abs(volume(source, hollow.output) - 56) < VolumeTolerance, "Workers changed source geometry");
}
} // namespace

int main()
{
    try
    {
        copyPolicies();
        oppositeCopies();
        concurrentLazyResults();
        copiesPreserveExactState();
        independentWorkers();
        std::cout << "Independent exact resource copies passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
