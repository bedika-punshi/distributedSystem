#ifndef STATS_MANAGER_H
#define STATS_MANAGER_H

#include <cstdint>
#include <mutex>

class StatsManager
{
private:
    std::mutex mutex;
    int64_t totalUploads;
    int64_t totalDownloads;
    int64_t totalDeletes;
    int64_t cacheHits;
    int64_t cacheMisses;
    int64_t nodeFailures;
    int64_t nodeRecoveries;
    int64_t filesStored;
    int64_t chunksStored;
    int64_t totalBytesStored;

public:
    StatsManager();

    void incrementUploads();
    void incrementDownloads();
    void incrementDeletes();
    void incrementCacheHit();
    void incrementCacheMiss();
    void incrementNodeFailures();
    void incrementNodeRecoveries();
    void incrementFilesStored(int64_t count = 1);
    void decrementFilesStored(int64_t count = 1);
    void incrementChunksStored(int64_t count = 1);
    void decrementChunksStored(int64_t count = 1);
    void addBytesStored(int64_t bytes);
    void subtractBytesStored(int64_t bytes);
    void reset();

    int64_t getTotalUploads();
    int64_t getTotalDownloads();
    int64_t getTotalDeletes();
    int64_t getCacheHits();
    int64_t getCacheMisses();
    int64_t getNodeFailures();
    int64_t getNodeRecoveries();
    int64_t getFilesStored();
    int64_t getChunksStored();
    int64_t getTotalBytesStored();
};

StatsManager& getStatsManager();

#endif