#include "GASpatialSubdivisionPolicy.h"

#include <iostream>
#include <stdexcept>
using namespace ga::spatial_scene;
void require(bool value)
{
    if (!value)
        throw std::runtime_error("Subdivision policy check failed");
}
int main()
{
    try
    {
        SubdivisionPolicy policy;
        policy.faceLimit = 100;
        policy.booleanTimeLimitMs = 20;
        policy.idleSteps = 3;
        policy.maxDepth = 2;
        policy.maxObjects = 10;
        policy.maxSnapshotFaces = 1000;
        DeferredSubdivision queue(policy);
        Object a{1, 1, {{0, 0, 0}, {2, 2, 2}}}, b{2, 1, a.bounds};
        queue.observe(a, 101, 0, true);
        queue.observe(b, 10, 0, true); // Idle alone must never trigger a split.
        require(!queue.select(2));
        queue.beginStep();
        queue.beginStep();
        require(!queue.select(2));
        queue.beginStep();
        auto ticket = queue.select(2);
        require(ticket && ticket->id == a.id && queue.current(*ticket));
        require(!queue.select(2)); // Deduplicate an attempted revision.
        queue.beginStep();
        queue.observe(a, 101, 0, true);
        require(!queue.current(*ticket)); // Even use without geometry change invalidates.
        ++a.revision;
        queue.observe(a, 101, 0, true);
        queue.observe(b, 10, 25, true); // Time trigger works below the face threshold.
        queue.beginStep();
        queue.observe(a, 101, 0, true);
        queue.beginStep();
        queue.beginStep();
        ticket = queue.select(2);
        require(ticket && ticket->id == b.id); // Older idle eligible object wins.
        queue.erase(b.id);
        require(!queue.current(*ticket));
        queue.beginStep();
        require(!queue.select(10)); // Total object budget.
        ticket = queue.select(2);
        require(ticket && ticket->id == a.id);
        queue.clear();
        require(!queue.current(*ticket));
        queue.observe(a, 101, 0, true, 2); // Depth cap.
        queue.observe(b, 1001, 0, true);   // Snapshot budget.
        for (int i = 0; i < 5; ++i)
            queue.beginStep();
        require(!queue.select(2));
        queue.clear();
        queue.observe(a, 101, 0, true);
        queue.observe(b, 10, 0, true);
        for (int i = 0; i < 3; ++i)
            queue.beginStep();
        queue.requestPrepartition(b.id);
        ticket = queue.select(2);
        require(ticket && ticket->id == b.id && ticket->reason == SubdivisionReason::Prepartition);
        ticket = queue.select(2);
        require(ticket && ticket->id == a.id && ticket->reason == SubdivisionReason::Overload);
        policy.enabled = false;
        DeferredSubdivision disabled(policy);
        disabled.observe(a, 101, 0, true);
        for (int i = 0; i < 5; ++i)
            disabled.beginStep();
        require(!disabled.select(1));
        policy.enabled = true;
        policy.minChildExtent = 1.1;
        DeferredSubdivision small(policy);
        small.observe(a, 101, 0, true);
        for (int i = 0; i < 5; ++i)
            small.beginStep();
        require(!small.select(1));
        // Initial partitioning is an explicit, one-level request independent of overload/idle.
        SubdivisionPolicy initialPolicy;
        initialPolicy.faceLimit = 0;
        initialPolicy.booleanTimeLimitMs = 0;
        DeferredSubdivision initial(initialPolicy);
        initial.observe(a, 12, 0, true);
        require(!initial.select(1));
        initial.requestPrepartition(a.id);
        auto first = initial.select(1);
        require(first && first->reason == SubdivisionReason::Prepartition && initial.current(*first));
        require(!initial.select(1));     // No repeated work for an already attempted revision.
        initial.observe(a, 12, 0, true); // Even use in the same step invalidates initial work.
        require(!initial.current(*first));
        initial.clear();
        initial.observe(a, 12, 0, true, 1);
        initial.requestPrepartition(a.id);
        require(!initial.select(1)); // Children are not recursively prepartitioned.
        initial.requestPrepartition(a.id, 2);
        require(initial.pending(1));
        const auto deeper = initial.select(1);
        require(deeper && deeper->depth == 1 && deeper->targetDepth == 2);
        require(!initial.pending(1) && initial.current(*deeper));
        initial.requestPrepartition(a.id, 3);
        require(!initial.current(*deeper) && initial.pending(1));
        const auto retargeted = initial.select(1);
        require(retargeted && retargeted->targetDepth == 3);
        initial.requestPrepartition(a.id, 1);
        require(!initial.current(*retargeted) && !initial.pending(1));
        initial.clear();
        initial.observe(a, 12, 0, true, 2);
        initial.requestPrepartition(a.id, 2);
        require(!initial.pending(1) && !initial.select(1));
        initial.requestPrepartition(a.id, 99);
        const auto capped = initial.select(1);
        require(capped && capped->targetDepth == initialPolicy.maxDepth);
        initial.clear();
        initial.observe(a, initialPolicy.maxSnapshotFaces + 1, 0, true);
        initial.requestPrepartition(a.id);
        require(!initial.select(1));
        initialPolicy.prepartitionOnLoad = false;
        DeferredSubdivision optOut(initialPolicy);
        optOut.observe(a, 12, 0, true);
        optOut.requestPrepartition(a.id);
        require(!optOut.select(1));
        initialPolicy.prepartitionOnLoad = true;
        initialPolicy.maxDepth = 0;
        DeferredSubdivision noDepth(initialPolicy);
        noDepth.observe(a, 12, 0, true);
        noDepth.requestPrepartition(a.id);
        require(!noDepth.select(1));
        initialPolicy.maxDepth = 1;
        DeferredSubdivision noRoom(initialPolicy);
        noRoom.observe(a, 12, 0, true);
        noRoom.requestPrepartition(a.id);
        require(!noRoom.select(initialPolicy.maxObjects));
        std::cout
            << "Initial partitioning, idle gating, time/face triggers, priority, invalidation and budgets passed\n";
        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
