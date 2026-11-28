#include "GASpatialOctree.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <stdexcept>

namespace ga::spatial_scene
{
namespace
{
constexpr double kInfinity = std::numeric_limits<double>::infinity();
void validate(const Bounds& b)
{
    if (!b.valid())
        throw std::invalid_argument("Octree bounds must be finite and ordered");
}
double outward(double v, double direction)
{
    const double next = std::nextafter(v, direction);
    return std::isfinite(next) ? next : v;
}
} // namespace
Bounds OctreeCell::bounds() const
{
    validate(rootBounds);
    // Round endpoint intervals outward at every level. Treating a rounded
    // midpoint as an exact endpoint can otherwise lose boundary intersections.
    auto loMin = rootBounds.min, loMax = loMin;
    auto hiMin = rootBounds.max, hiMax = hiMin;
    for (auto octant : path)
    {
        if (octant >= topology::kChildCount)
            throw std::invalid_argument("Invalid octant");
        for (int a = 0; a < topology::kAxisCount; ++a)
        {
            const double lower = outward(std::midpoint(loMin[a], hiMin[a]), -kInfinity);
            const double upper = outward(std::midpoint(loMax[a], hiMax[a]), kInfinity);
            if (octant & topology::highSideMask(a))
            {
                loMin[a] = lower;
                loMax[a] = upper;
            }
            else
            {
                hiMin[a] = lower;
                hiMax[a] = upper;
            }
        }
    }
    Bounds b{loMin, hiMax};
    for (int a = 0; a < topology::kAxisCount; ++a)
    {
        b.min[a] = std::max(b.min[a], rootBounds.min[a]);
        b.max[a] = std::min(b.max[a], rootBounds.max[a]);
    }
    return b;
}
OctreeCell OctreeCell::child(unsigned char octant) const
{
    if (octant >= topology::kChildCount)
        throw std::invalid_argument("Invalid octant");
    auto next = *this;
    next.path.push_back(octant);
    return next;
}
struct Octree::Impl
{
    struct Node
    {
        OctreeCell cell;
        Bounds envelope;
        std::optional<Object> object;
        Node* parent = nullptr;
        std::array<std::unique_ptr<Node>, topology::kChildCount> children;
    };
    ObjectId nextId = 1;
    std::map<ObjectId, std::unique_ptr<Node>> roots;
    std::map<ObjectId, Node*> leaves;
    ObjectId allocate()
    {
        if (nextId == std::numeric_limits<ObjectId>::max())
            throw std::overflow_error("Octree IDs exhausted");
        return nextId++;
    }
    std::size_t prune(Node* node)
    {
        std::size_t removed = 0;
        while (node && !node->object &&
               std::none_of(node->children.begin(), node->children.end(),
                            [](const auto& p)
                            {
                                return bool(p);
                            }))
        {
            auto* parent = node->parent;
            if (parent)
                parent->children[node->cell.path.back()].reset();
            else
                roots.erase(node->cell.root);
            node = parent;
            ++removed;
        }
        return removed;
    }
};
Octree::Octree()
    : impl_(std::make_unique<Impl>())
{
}
Octree::~Octree() = default;
ObjectId Octree::insert(const Bounds& bounds)
{
    validate(bounds);
    const auto id = impl_->allocate();
    auto node = std::make_unique<Impl::Node>();
    node->cell = {id, bounds, {}};
    node->envelope = bounds;
    node->object = Object{id, 1, bounds};
    auto* ptr = node.get();
    impl_->roots.emplace(id, std::move(node));
    try
    {
        impl_->leaves.emplace(id, ptr);
    }
    catch (...)
    {
        impl_->roots.erase(id);
        throw;
    }
    return id;
}
void Octree::update(ObjectId id, const Bounds& bounds)
{
    validate(bounds);
    auto*& node = impl_->leaves.at(id);
    const auto revision = node->object->revision;
    if (revision == std::numeric_limits<std::uint64_t>::max())
        throw std::overflow_error("Revision exhausted");
    if (!node->envelope.contains(bounds))
    {
        const auto rootId = impl_->allocate();
        auto replacement = std::make_unique<Impl::Node>();
        replacement->cell = {rootId, bounds, {}};
        replacement->envelope = bounds;
        replacement->object = Object{id, revision + 1, bounds};
        auto* ptr = replacement.get();
        impl_->roots.emplace(rootId, std::move(replacement));
        auto* old = node;
        node = ptr;
        old->object.reset();
        impl_->prune(old);
    }
    else
        node->object = Object{id, revision + 1, bounds};
}
void Octree::reduce(std::span<const OctreeReduction> changes)
{
    std::vector<ObjectId> ids;
    ids.reserve(changes.size());
    for (const auto& change : changes)
    {
        const auto found = impl_->leaves.find(change.id);
        if (found == impl_->leaves.end() || found->second->object->revision != change.revision)
            throw std::invalid_argument("Stale octree reduction");
        if (change.bounds)
        {
            validate(*change.bounds);
            if (!found->second->object->bounds.contains(*change.bounds))
                throw std::invalid_argument("Reduction cannot expand geometry bounds");
            if (change.revision == std::numeric_limits<std::uint64_t>::max())
                throw std::overflow_error("Revision exhausted");
        }
        ids.push_back(change.id);
    }
    std::sort(ids.begin(), ids.end());
    if (std::adjacent_find(ids.begin(), ids.end()) != ids.end())
        throw std::invalid_argument("Duplicate octree reduction");
    // No allocations or host callbacks below; pruning does not relocate surviving leaves.
    for (const auto& change : changes)
    {
        if (change.bounds)
            impl_->leaves.find(change.id)->second->object = Object{change.id, change.revision + 1, *change.bounds};
        else
            erase(change.id);
    }
}
bool Octree::erase(ObjectId id)
{
    return eraseWithStatistics(id).erased;
}
OctreeEraseResult Octree::eraseWithStatistics(ObjectId id)
{
    auto it = impl_->leaves.find(id);
    if (it == impl_->leaves.end())
        return {};
    auto* node = it->second;
    impl_->leaves.erase(it);
    node->object.reset();
    const auto removed = impl_->prune(node);
    return {true, removed - 1};
}
// Clear the tree without resetting IDs so stale workers cannot match new objects.
void Octree::clear()
{
    impl_->leaves.clear();
    impl_->roots.clear();
}
std::optional<Object> Octree::get(ObjectId id) const
{
    const auto it = impl_->leaves.find(id);
    return it == impl_->leaves.end() ? std::nullopt : it->second->object;
}
std::optional<OctreeCell> Octree::cell(ObjectId id) const
{
    const auto it = impl_->leaves.find(id);
    return it == impl_->leaves.end() ? std::nullopt : std::optional(it->second->cell);
}
std::size_t Octree::size() const noexcept
{
    return impl_->leaves.size();
}
std::size_t Octree::rootCount() const noexcept
{
    return impl_->roots.size();
}
std::vector<ObjectId> Octree::ids() const
{
    std::vector<ObjectId> result;
    result.reserve(size());
    for (const auto& [id, node] : impl_->leaves)
        result.push_back(id);
    return result;
}
QueryResult Octree::query(const Bounds& bounds) const
{
    validate(bounds);
    QueryResult result;
    std::vector<const Impl::Node*> stack;
    for (const auto& [id, root] : impl_->roots)
        stack.push_back(root.get());
    while (!stack.empty())
    {
        const auto* node = stack.back();
        stack.pop_back();
        ++result.visitedCells;
        if (!node->envelope.overlaps(bounds))
            continue;
        if (node->object)
        {
            ++result.testedObjects;
            if (node->object->bounds.overlaps(bounds))
                result.ids.push_back(node->object->id);
        }
        else
            for (const auto& child : node->children)
                if (child)
                    stack.push_back(child.get());
    }
    std::sort(result.ids.begin(), result.ids.end());
    return result;
}
std::vector<ObjectId> Octree::split(ObjectId parent, std::uint64_t revision, std::span<const OctreeChild> children,
                                    std::size_t maxObjects, const std::function<void(std::span<const Object>)>& prepare)
{
    auto* node = impl_->leaves.at(parent);
    if (node->object->revision != revision)
        throw std::invalid_argument("Stale octree split");
    if (children.empty() || children.size() > topology::kChildCount || size() - 1 > maxObjects ||
        children.size() > maxObjects - (size() - 1))
        throw std::invalid_argument("Octree split capacity exceeded");
    std::array<std::unique_ptr<Impl::Node>, topology::kChildCount> pending;
    std::vector<ObjectId> ids;
    std::vector<Object> objects;
    ids.reserve(children.size());
    objects.reserve(children.size());
    for (const auto& child : children)
    {
        validate(child.geometryBounds);
        if (child.octant >= topology::kChildCount || pending[child.octant])
            throw std::invalid_argument("Duplicate/invalid octant");
        auto next = std::make_unique<Impl::Node>();
        next->cell = node->cell.child(child.octant);
        next->envelope = next->cell.bounds();
        // Clamp child enclosures to the parent to preserve containment during traversal.
        for (int a = 0; a < topology::kAxisCount; ++a)
        {
            next->envelope.min[a] = std::max(next->envelope.min[a], node->envelope.min[a]);
            next->envelope.max[a] = std::min(next->envelope.max[a], node->envelope.max[a]);
        }
        if (!next->envelope.contains(child.geometryBounds))
            throw std::invalid_argument("Child geometry outside octant");
        const auto id = impl_->allocate();
        next->object = Object{id, 1, child.geometryBounds};
        next->parent = node;
        ids.push_back(id);
        objects.push_back(*next->object);
        pending[child.octant] = std::move(next);
    }
    // Finish allocations and host preparation before publishing the replacement;
    // failure leaves the parent intact. Map merge with std::less needs no allocation.
    std::map<ObjectId, Impl::Node*> lookup;
    for (const auto& next : pending)
        if (next)
            lookup.emplace(next->object->id, next.get());
    if (prepare)
        prepare(objects);
    impl_->leaves.merge(lookup);
    node->children.swap(pending);
    node->object.reset();
    impl_->leaves.erase(parent);
    return ids;
}
} // namespace ga::spatial_scene
