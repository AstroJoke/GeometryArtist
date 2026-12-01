#include <GAHelicalMesh.h>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <map>
#include <source_location>
#include <stdexcept>
using namespace ga::parametric;
void require(bool ok, std::source_location at = std::source_location::current())
{
    if (!ok)
        throw std::runtime_error("parametric test line " + std::to_string(at.line()));
}
template <class F> void rejects(F fn)
{
    bool rejected = false;
    try
    {
        fn();
    }
    catch (const std::exception&)
    {
        rejected = true;
    }
    require(rejected);
}
void topology(const HelicalMesh& mesh)
{
    std::map<std::pair<std::size_t, std::size_t>, std::pair<int, int>> edges;
    double volume = 0;
    for (const auto face : mesh.triangles)
    {
        for (std::size_t j = 0; j < 3; ++j)
        {
            const auto a = face[j], b = face[(j + 1) % 3];
            require(a < mesh.vertices.size() && b < mesh.vertices.size() && a != b);
            auto& entry = edges[std::minmax(a, b)];
            ++entry.first;
            entry.second += (a < b ? 1 : -1);
        }
        const auto a = mesh.vertices[face[0]], b = mesh.vertices[face[1]], c = mesh.vertices[face[2]];
        volume += a[0] * (b[1] * c[2] - b[2] * c[1]) + a[1] * (b[2] * c[0] - b[0] * c[2]) +
                  a[2] * (b[0] * c[1] - b[1] * c[0]);
    }
    for (const auto& [key, value] : edges)
        require(value.first == 2 && value.second == 0);
    require(mesh.vertices.size() + mesh.triangles.size() == edges.size() + 2);
    require(volume > 0);
}
int main()
{
    try
    {
        std::vector<ProfilePoint> profile{{0, 0}, {0.4, 0}, {0.4, 0.2}, {0.2, 0.2}, {0.2, 0.5}, {0, 0.5}};
        HelicalParameters parameters;
        parameters.radius = 2;
        parameters.lead = 1;
        parameters.turns = 2.25;
        for (auto hand : {HelixHand::Right, HelixHand::Left})
        {
            parameters.hand = hand;
            const auto mesh = generateHelicalMesh(profile, parameters);
            topology(mesh);
            require(mesh.vertices.size() == (mesh.segmentCount + 1) * profile.size());
            require(mesh.triangles.size() == 2 * mesh.segmentCount * profile.size() + 2 * (profile.size() - 2));
            require(mesh.railChordErrorBound <= parameters.maxRailChordError);
            const auto first = mesh.vertices.front(), last = mesh.vertices[mesh.segmentCount * profile.size()];
            require(std::abs(last[1] - first[1] - parameters.lead * parameters.turns) < 1e-12);
            require(std::abs(last[0]) < 1e-12);
            require(std::abs(last[2] - (hand == HelixHand::Right ? -2 : 2)) < 1e-12);
        }
        auto reversed = profile;
        std::reverse(reversed.begin(), reversed.end());
        reversed.push_back(reversed.front());
        topology(generateHelicalMesh(reversed, parameters));
        auto fine = parameters;
        fine.maxRailChordError = 1e-4;
        require(generateHelicalMesh(profile, fine).segmentCount >
                generateHelicalMesh(profile, parameters).segmentCount);
        auto invalid = parameters;
        invalid.lead = 0.5;
        rejects(
            [&]
            {
                generateHelicalMesh(profile, invalid);
            });
        invalid = parameters;
        invalid.maxVertices = 10;
        rejects(
            [&]
            {
                generateHelicalMesh(profile, invalid);
            });
        invalid = parameters;
        invalid.turns = std::numeric_limits<double>::infinity();
        rejects(
            [&]
            {
                generateHelicalMesh(profile, invalid);
            });
        const std::vector<ProfilePoint> crossed{{0, 0}, {1, 0.4}, {0, 0.4}, {1, 0}};
        rejects(
            [&]
            {
                generateHelicalMesh(crossed, parameters);
            });
        const std::vector<ProfilePoint> axis{{-2, 0}, {1, 0}, {0, 0.4}};
        rejects(
            [&]
            {
                generateHelicalMesh(axis, parameters);
            });
        const std::vector<ProfilePoint> backtrack{{0, 0}, {1, 0}, {0.5, 0}, {0.5, 0.4}, {0, 0.4}};
        rejects(
            [&]
            {
                generateHelicalMesh(backtrack, parameters);
            });
        const std::vector<ProfilePoint> redundant{{0, 0}, {0.2, 0}, {0.4, 0}, {0.4, 0.4}, {0, 0.4}};
        require(generateHelicalMesh(redundant, parameters).profileVertexCount == 4);
        std::cout << "Helical mesh topology and parameter checks passed\n";
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
