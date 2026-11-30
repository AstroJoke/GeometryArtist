#include "GASpatialOctree.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
using namespace ga::spatial_scene;
void require(bool v, const char* msg)
{
    if (!v)
        throw std::runtime_error(msg);
}
template <class F> void rejects(F&& f)
{
    bool rejected = false;
    try
    {
        f();
    }
    catch (const std::exception&)
    {
        rejected = true;
    }
    require(rejected, "Invalid mutation accepted");
}
std::vector<OctreeChild> children(const Bounds& b)
{
    std::vector<OctreeChild> result;
    for (unsigned char i = 0; i < 8; ++i)
    {
        auto c = b;
        for (int a = 0; a < 3; ++a)
            if (i & (1u << a))
                c.min[a] = (b.min[a] + b.max[a]) / 2;
            else
                c.max[a] = (b.min[a] + b.max[a]) / 2;
        result.push_back({i, c});
    }
    return result;
}
void compare(const Octree& tree, const Bounds& query)
{
    std::vector<ObjectId> expected;
    for (auto id : tree.ids())
        if (tree.get(id)->bounds.overlaps(query))
            expected.push_back(id);
    require(tree.query(query).ids == expected, "Octree query differs from exhaustive overlap");
}
int main()
{
    try
    {
        static_assert(__cplusplus >= 202002L, "SpatialScene requires C++20");
        Octree removalTree;
        const Bounds removalBounds{{0, 0, 0}, {2, 2, 2}};
        const auto removalRoot = removalTree.insert(removalBounds);
        const auto removalLeaves = removalTree.split(removalRoot, 1, children(removalBounds), 8);
        for (std::size_t i = 0; i < removalLeaves.size(); ++i)
        {
            const auto removed = removalTree.eraseWithStatistics(removalLeaves[i]);
            require(removed.erased && removed.prunedAncestors == (i + 1 == removalLeaves.size() ? 1u : 0u),
                    "Leaf deletion and empty-parent reclamation were conflated");
        }
        const auto absent = removalTree.eraseWithStatistics(removalRoot);
        require(!absent.erased && absent.prunedAncestors == 0, "Missing ID reported deletion");
        const auto singleRoot = removalTree.insert(removalBounds);
        const auto singleRemoved = removalTree.eraseWithStatistics(singleRoot);
        require(singleRemoved.erased && singleRemoved.prunedAncestors == 0, "Root leaf counted as ancestor");
        Octree tree;
        const Bounds root{{-4, -4, -4}, {4, 4, 4}};
        auto id = tree.insert(root);
        auto parts = children(root);
        rejects(
            [&]
            {
                tree.split(id, 2, parts, 8);
            });
        rejects(
            [&]
            {
                tree.split(id, 1, parts, 7);
            });
        rejects(
            [&]
            {
                tree.split(id, 1, parts, 8,
                           [](auto)
                           {
                               throw std::runtime_error("prepare failed");
                           });
            });
        require(tree.size() == 1 && tree.get(id)->revision == 1, "Split rollback failed");
        auto duplicate = parts;
        duplicate[1].octant = 0;
        rejects(
            [&]
            {
                tree.split(id, 1, duplicate, 8);
            });
        auto wrong = parts;
        wrong[0].geometryBounds = root;
        rejects(
            [&]
            {
                tree.split(id, 1, wrong, 8);
            });
        require(tree.size() == 1, "Rejected split damaged parent");
        auto ids = tree.split(id, 1, parts, 8);
        require(!tree.get(id) && ids.size() == 8 && tree.rootCount() == 1, "Eight-way topology incorrect");
        for (unsigned char i = 0; i < 8; ++i)
            require(tree.cell(ids[i])->path == std::vector<unsigned char>{i}, "Octant identity incorrect");
        auto address = *tree.cell(ids[0]);
        tree.update(ids[0], {{-4, -4, -4}, {-3, -3, -3}});
        require(tree.cell(ids[0])->path == address.path && tree.get(ids[0])->revision == 2, "Shrink moved cell");
        compare(tree, {{0, 0, 0}, {0, 0, 0}}); // Shared center/face contact must not be missed.
        // Split another level and retain fixed root/path.
        auto nested = tree.split(ids[7], 1, children(parts[7].geometryBounds), 64);
        require(tree.cell(nested[5])->path == std::vector<unsigned char>({7, 5}), "Nested cell identity incorrect");
        auto oldRoot = tree.cell(ids[0])->root;
        tree.update(ids[0], {{20, 20, 20}, {21, 21, 21}});
        require(tree.rootCount() == 2 && tree.cell(ids[0])->root != oldRoot && tree.cell(ids[0])->path.empty(),
                "Local relocation failed");
        // A single occupied octant is valid, and repeated shrinking can descend.
        auto single = tree.split(ids[0], 3, std::vector<OctreeChild>{{0, {{20, 20, 20}, {20.5, 20.5, 20.5}}}}, 64);
        require(single.size() == 1 && tree.cell(single[0])->path.size() == 1, "Sparse one-child split failed");
        std::mt19937 rng(42);
        std::uniform_real_distribution<double> coord(-10, 25);
        for (int i = 0; i < 1000; ++i)
        {
            Bounds q;
            for (int a = 0; a < 3; ++a)
            {
                auto x = coord(rng), y = coord(rng);
                q.min[a] = std::min(x, y);
                q.max[a] = std::max(x, y);
            }
            compare(tree, q);
        }
        for (auto leaf : tree.ids())
            tree.erase(leaf);
        require(tree.rootCount() == 0 && tree.size() == 0, "Empty branches not pruned");
        auto next = tree.insert(root);
        tree.clear();
        require(tree.insert(root) > next, "IDs reused after clear");
        rejects(
            [&]
            {
                tree.insert({{0, 0, 0}, {INFINITY, 1, 1}});
            });
        // Extreme finite roots and sub-ULP cells remain conservative and finite.
        const double m = std::numeric_limits<double>::max();
        OctreeCell extreme{1, {{-m, -m, -m}, {m, m, m}}, {7, 0, 7}};
        require(extreme.bounds().valid(), "Extreme midpoint overflow");
        OctreeCell tiny{1, {{1, 1, 1}, {std::nextafter(1., 2.), std::nextafter(1., 2.), std::nextafter(1., 2.)}}, {}};
        for (int i = 0; i < 80; ++i)
            tiny = tiny.child(7);
        require(tiny.bounds().valid() && tiny.bounds().max[0] >= std::nextafter(1., 2.), "Deep bounds lost endpoint");
        Octree transaction;
        const auto parent = transaction.insert(root);
        const auto leaves = transaction.split(parent, 1, children(root), 8);
        const auto original = *transaction.get(leaves[0]);
        const auto originalCell = *transaction.cell(leaves[0]);
        const std::vector<OctreeReduction> stale{{leaves[0], 1, std::nullopt}, {leaves[1], 2, std::nullopt}};
        rejects(
            [&]
            {
                transaction.reduce(stale);
            });
        require(transaction.size() == 8 && transaction.get(leaves[0])->revision == original.revision,
                "Stale batch partially published");
        rejects(
            [&]
            {
                transaction.reduce(
                    std::vector<OctreeReduction>{{leaves[0], 1, std::nullopt}, {leaves[0], 1, std::nullopt}});
            });
        rejects(
            [&]
            {
                transaction.reduce(std::vector<OctreeReduction>{{leaves[0], 1, root}});
            });
        auto reduced = original.bounds;
        reduced.max[0] = reduced.min[0];
        transaction.reduce(std::vector<OctreeReduction>{{leaves[0], 1, reduced}, {leaves[1], 1, std::nullopt}});
        require(transaction.size() == 7 && !transaction.get(leaves[1]) && transaction.get(leaves[0])->revision == 2 &&
                    transaction.cell(leaves[0])->path == originalCell.path,
                "Atomic reduction moved or lost a surviving leaf");
        std::cout << "Octree topology, sparse cells, transactions, relocation and conservative queries passed\n";
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
