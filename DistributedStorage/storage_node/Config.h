#ifndef CONFIG_H
#define CONFIG_H

#include <chrono>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// All configuration comes from environment variables; the README lists them.
// Malformed or out-of-range values throw instead of silently using a default.
std::string envString(const char* name, const std::string& fallback);
int64_t envInt(const char* name, int64_t fallback, int64_t min, int64_t max);
bool envBool(const char* name, bool fallback);

struct CoordinatorConfig
{
    using ms = std::chrono::milliseconds;

    std::vector<std::pair<std::string, std::string>> nodes; // name, address
    std::string metadataPath = ":memory:";

    int replicationFactor = 3;
    int writeQuorum = 2; // replicas that must confirm a write
    int virtualNodes = 128;

    int64_t chunkSize = 4 << 20;
    int64_t maxFileSize = int64_t{1} << 30;
    int64_t cacheBytes = 256 << 20;

    ms heartbeatInterval{1000};
    ms heartbeatTimeout{500};
    int heartbeatMaxMisses = 3; // consecutive misses until a node is DOWN

    int readRounds = 3; // passes over all replicas before a read fails
    ms retryBackoff{50};

    ms maintenanceInterval{5000};
    ms scrubInterval{3600 * 1000}; // 0 disables the periodic scrubber
    int64_t orphanGraceSeconds = 600;
    int recoveryParallelism = 4;

    static CoordinatorConfig fromEnv();
};

// "Node1=host:port,Node2=host:port"
std::vector<std::pair<std::string, std::string>>
parseNodeList(const std::string& text);

#endif
