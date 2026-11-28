#pragma once
#include "GASpatialGrid.h"

#include <functional>
#include <memory>
#include <optional>
#include <span>

namespace ga::spatial_scene
{
// C++20. Each imported block starts a fixed-domain tree; geometry belongs
// only to leaves, while internal nodes remain stable across cuts.
struct OctreeCell
{
    ObjectId root = 0;
    Bounds rootBounds;
    std::vector<unsigned char> path;
    // Return an outward-rounded query enclosure; adapters reconstruct
    // exact dyadic clipping planes from rootBounds and path.
    Bounds bounds() const;
    OctreeCell child(unsigned char octant) const;
};
struct OctreeChild
{
    unsigned char octant;
    Bounds geometryBounds;
};

struct OctreeEraseResult
{
    bool erased = false;
    std::size_t prunedAncestors = 0; // Excludes the erased leaf.
};

// Validate all leaf revisions and bounds before applying any shrink or removal.
struct OctreeReduction
{
    ObjectId id = 0;
    std::uint64_t revision = 0;
    std::optional<Bounds> bounds;
};

class Octree
{
public:
    Octree();
    ~Octree();
    Octree(const Octree&) = delete;
    Octree& operator=(const Octree&) = delete;
    ObjectId insert(const Bounds& bounds);
    // Shrinking stays in the same cell. Motion beyond it detaches only
    // this leaf into a new root, preserving ID and incrementing revision.
    void update(ObjectId id, const Bounds& bounds);
    bool erase(ObjectId id);
    OctreeEraseResult eraseWithStatistics(ObjectId id);
    void clear();
    void reduce(std::span<const OctreeReduction> changes);
    std::optional<Object> get(ObjectId id) const;
    std::optional<OctreeCell> cell(ObjectId id) const;
    std::size_t size() const noexcept;
    std::size_t rootCount() const noexcept;
    std::vector<ObjectId> ids() const;
    QueryResult query(const Bounds& bounds) const;
    // Atomically replace a current leaf with occupied child octants.
    // prepare runs before publication, may throw, and must not mutate this tree;
    // adapters can prepare ownership tables without exposing a partial split.
    std::vector<ObjectId> split(ObjectId parent, std::uint64_t revision, std::span<const OctreeChild> children,
                                std::size_t maxObjects,
                                const std::function<void(std::span<const Object>)>& prepare = {});

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace ga::spatial_scene
