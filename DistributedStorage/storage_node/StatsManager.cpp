#include "StatsManager.h"

StatsManager::StatsManager()
    : totalUploads(0),
      totalDownloads(0),
      totalDeletes(0),
      cacheHits(0),
      cacheMisses(0),
      nodeFailures(0),
      nodeRecoveries(0),
      filesStored(0),
      chunksStored(0),
      totalBytesStored(0)
{
}

void StatsManager::incrementUploads()
{
    std::lock_guard<std::mutex> lock(mutex);
    ++totalUploads;
}

void StatsManager::incrementDownloads()
{
    std::lock_guard<std::mutex> lock(mutex);
    ++totalDownloads;
}

void StatsManager::incrementDeletes()
{
    std::lock_guard<std::mutex> lock(mutex);
    ++totalDeletes;
}

void StatsManager::incrementCacheHit()
{
    std::lock_guard<std::mutex> lock(mutex);
    ++cacheHits;
}

void StatsManager::incrementCacheMiss()
{
    std::lock_guard<std::mutex> lock(mutex);
    ++cacheMisses;
}

void StatsManager::incrementNodeFailures()
{
    std::lock_guard<std::mutex> lock(mutex);
    ++nodeFailures;
}

void StatsManager::incrementNodeRecoveries()
{
    std::lock_guard<std::mutex> lock(mutex);
    ++nodeRecoveries;
}

void StatsManager::incrementFilesStored(int64_t count)
{
    std::lock_guard<std::mutex> lock(mutex);
    filesStored += count;
}

void StatsManager::decrementFilesStored(int64_t count)
{
    std::lock_guard<std::mutex> lock(mutex);
    filesStored -= count;
    if(filesStored < 0)
    {
        filesStored = 0;
    }
}

void StatsManager::incrementChunksStored(int64_t count)
{
    std::lock_guard<std::mutex> lock(mutex);
    chunksStored += count;
}

void StatsManager::decrementChunksStored(int64_t count)
{
    std::lock_guard<std::mutex> lock(mutex);
    chunksStored -= count;
    if(chunksStored < 0)
    {
        chunksStored = 0;
    }
}

void StatsManager::addBytesStored(int64_t bytes)
{
    std::lock_guard<std::mutex> lock(mutex);
    totalBytesStored += bytes;
}

void StatsManager::subtractBytesStored(int64_t bytes)
{
    std::lock_guard<std::mutex> lock(mutex);
    totalBytesStored -= bytes;
    if(totalBytesStored < 0)
    {
        totalBytesStored = 0;
    }
}

int64_t StatsManager::getTotalUploads()
{
    std::lock_guard<std::mutex> lock(mutex);
    return totalUploads;
}

int64_t StatsManager::getTotalDownloads()
{
    std::lock_guard<std::mutex> lock(mutex);
    return totalDownloads;
}

int64_t StatsManager::getTotalDeletes()
{
    std::lock_guard<std::mutex> lock(mutex);
    return totalDeletes;
}

int64_t StatsManager::getCacheHits()
{
    std::lock_guard<std::mutex> lock(mutex);
    return cacheHits;
}

int64_t StatsManager::getCacheMisses()
{
    std::lock_guard<std::mutex> lock(mutex);
    return cacheMisses;
}

int64_t StatsManager::getNodeFailures()
{
    std::lock_guard<std::mutex> lock(mutex);
    return nodeFailures;
}

int64_t StatsManager::getNodeRecoveries()
{
    std::lock_guard<std::mutex> lock(mutex);
    return nodeRecoveries;
}

int64_t StatsManager::getFilesStored()
{
    std::lock_guard<std::mutex> lock(mutex);
    return filesStored;
}

int64_t StatsManager::getChunksStored()
{
    std::lock_guard<std::mutex> lock(mutex);
    return chunksStored;
}

int64_t StatsManager::getTotalBytesStored()
{
    std::lock_guard<std::mutex> lock(mutex);
    return totalBytesStored;
}

void StatsManager::reset()
{
    std::lock_guard<std::mutex> lock(mutex);
    totalUploads = 0;
    totalDownloads = 0;
    totalDeletes = 0;
    cacheHits = 0;
    cacheMisses = 0;
    nodeFailures = 0;
    nodeRecoveries = 0;
    filesStored = 0;
    chunksStored = 0;
    totalBytesStored = 0;
}

StatsManager& getStatsManager()
{
    static StatsManager instance;
    return instance;
}
