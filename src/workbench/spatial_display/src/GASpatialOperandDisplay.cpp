#include "GASpatialOperandDisplay.h"

#include <algorithm>
#include <limits>
#include <stdexcept>

void gaAppendSpatialOperand(ga::render::MeshFrame& frame, const GASpatialOperandDisplay& operand)
{
    if (!operand.geometry)
        throw std::invalid_argument("Operand display requires geometry");
    auto id = (std::numeric_limits<std::uint64_t>::max)();
    while (std::any_of(frame.meshes.begin(), frame.meshes.end(),
                       [id](const auto& draw)
                       {
                           return draw.id == id;
                       }))
    {
        if (--id == 0)
            throw std::overflow_error("No frame-local operand ID available");
    }
    ga::render::MeshDraw draw;
    draw.id = id;
    draw.geometry = operand.geometry;
    draw.model = operand.model;
    draw.color = GASpatialDefaultOperandColor;
    draw.wireframe = true;
    frame.meshes.push_back(std::move(draw));
}
