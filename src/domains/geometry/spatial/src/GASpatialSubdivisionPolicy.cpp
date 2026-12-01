#include "GASpatialSubdivisionPolicy.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ga::spatial_scene
{
DeferredSubdivision::DeferredSubdivision(SubdivisionPolicy policy)
    : policy_(policy)
{
    if (!std::isfinite(policy.booleanTimeLimitMs) || policy.booleanTimeLimitMs < 0 ||
        !std::isfinite(policy.minChildExtent) || policy.minChildExtent < 0 || !policy.idleSteps ||
        !policy.maxSnapshotFaces || !policy.maxObjects)
        throw std::invalid_argument("Invalid subdivision policy");
}
void DeferredSubdivision::beginStep()
{
    ++step_;
}
void DeferredSubdivision::observe(const Object& object, std::size_t faces, double ms, bool used, unsigned initialDepth)
{
    auto [it, inserted] = states_.try_emplace(object.id);
    auto& state = it->second;
    if (inserted)
    {
        state.ticket.id = object.id;
        state.ticket.lastUsed = step_;
    }
    state.ticket.revision = object.revision;
    state.ticket.depth = initialDepth;
    if (used)
    {
        state.ticket.lastUsed = step_;
        // Foreground use cancels initial partitioning; old work cannot replace a newer result.
        state.prepartitionRequested = false;
    }
    state.bounds = object.bounds;
    state.faces = faces;
    // Overload remains latched until removal/replacement; a faster sample does not cancel maintenance.
    state.overLimit = state.overLimit || (policy_.faceLimit && faces >= policy_.faceLimit) ||
                      (policy_.booleanTimeLimitMs > 0 && ms >= policy_.booleanTimeLimitMs);
}
void DeferredSubdivision::requestPrepartition(ObjectId id, unsigned targetDepth)
{
    const auto it = states_.find(id);
    targetDepth = std::min(targetDepth, policy_.maxDepth);
    if (it == states_.end() || !policy_.prepartitionOnLoad)
        return;
    if (it->second.ticket.depth >= targetDepth)
    {
        it->second.prepartitionRequested = false;
        return;
    }
    {
        auto& state = it->second;
        if (!state.prepartitionRequested || state.ticket.targetDepth != targetDepth)
            state.attemptedRevision = 0;
        state.ticket.targetDepth = targetDepth;
        state.prepartitionRequested = true;
    }
}
bool DeferredSubdivision::eligible(const State& state) const
{
    const auto& ticket = state.ticket;
    if (ticket.depth >= policy_.maxDepth || state.faces > policy_.maxSnapshotFaces ||
        state.attemptedRevision == ticket.revision)
        return false;
    if (!state.prepartitionRequested && (!state.overLimit || step_ - ticket.lastUsed < policy_.idleSteps))
        return false;
    for (int axis = 0; axis < topology::kAxisCount; ++axis)
        if (state.bounds.max[axis] - state.bounds.min[axis] <= topology::kSidesPerAxis * policy_.minChildExtent)
            return false;
    return true;
}
bool DeferredSubdivision::pending(std::size_t count) const
{
    return policy_.enabled && count < policy_.maxObjects &&
           std::any_of(states_.begin(), states_.end(), [this](const auto& entry) { return eligible(entry.second); });
}
void DeferredSubdivision::erase(ObjectId id)
{
    states_.erase(id);
}
void DeferredSubdivision::clear()
{
    states_.clear();
}
std::optional<SubdivisionTicket> DeferredSubdivision::select(std::size_t count)
{
    if (!policy_.enabled || count >= policy_.maxObjects)
        return std::nullopt;
    State* candidate = nullptr;
    for (auto& [id, state] : states_)
    {
        const auto& t = state.ticket;
        const bool initial = state.prepartitionRequested;
        if (!eligible(state))
            continue;
        if (!candidate || (initial && !candidate->prepartitionRequested) ||
            (initial == candidate->prepartitionRequested && t.lastUsed < candidate->ticket.lastUsed))
            candidate = &state;
    }
    if (!candidate)
        return std::nullopt;
    // Explicit initial requests precede idle overload maintenance; never retry
    // a failed or stale split on the same geometry revision.
    candidate->attemptedRevision = candidate->ticket.revision;
    auto ticket = candidate->ticket;
    ticket.reason = candidate->prepartitionRequested ? SubdivisionReason::Prepartition : SubdivisionReason::Overload;
    return ticket;
}
bool DeferredSubdivision::current(const SubdivisionTicket& ticket) const
{
    // A changed revision or last-use step invalidates the task; foreground cuts win.
    const auto it = states_.find(ticket.id);
    return it != states_.end() && it->second.ticket.revision == ticket.revision &&
           it->second.attemptedRevision == ticket.revision &&
           it->second.ticket.lastUsed == ticket.lastUsed && it->second.ticket.depth == ticket.depth &&
           it->second.ticket.targetDepth == ticket.targetDepth &&
           (ticket.reason == SubdivisionReason::Prepartition ? it->second.prepartitionRequested
                                                             : !it->second.prepartitionRequested && step_ - ticket.lastUsed >= policy_.idleSteps);
}
} // namespace ga::spatial_scene
