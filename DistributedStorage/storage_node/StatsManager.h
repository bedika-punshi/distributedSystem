#ifndef STATS_MANAGER_H
#define STATS_MANAGER_H

#include <atomic>
#include <cstdint>

// Event counters since start (or the last cluster reset). They are independent
// atomics, so recording an event never takes a lock. Totals that describe
// stored data (files, chunks, bytes) are not counted here: they are derived
// from the metadata store so they cannot drift and survive restarts.
struct StatsManager
{
    using Counter = std::atomic<int64_t>;

    Counter uploads{0};
    Counter downloads{0};
    Counter deletes{0};
    Counter cacheHits{0};
    Counter cacheMisses{0};
    Counter nodeFailures{0};
    Counter nodeRecoveries{0};
    Counter chunksRecovered{0};
    Counter chunksRebalanced{0};
    Counter corruptionsDetected{0};
    Counter corruptionsRepaired{0};
    Counter orphansRemoved{0};
    Counter replicaFallbacks{0};
    Counter scrubRuns{0};

    double cacheHitRate() const
    {
        const double hits = static_cast<double>(cacheHits.load());
        const double total = hits + static_cast<double>(cacheMisses.load());
        return total > 0 ? hits / total : 0.0;
    }

    void reset()
    {
        for(Counter* c : {&uploads, &downloads, &deletes, &cacheHits,
                          &cacheMisses, &nodeFailures, &nodeRecoveries,
                          &chunksRecovered, &chunksRebalanced,
                          &corruptionsDetected, &corruptionsRepaired,
                          &orphansRemoved, &replicaFallbacks, &scrubRuns})
        {
            c->store(0);
        }
    }
};

#endif
