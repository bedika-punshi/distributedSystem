#include "Config.h"

#include <algorithm>
#include <cstdlib>
#include <set>
#include <stdexcept>

using namespace std;

string envString(const char* name, const string& fallback)
{
    const char* value = getenv(name);
    return value && *value ? value : fallback;
}

int64_t envInt(const char* name, int64_t fallback, int64_t min, int64_t max)
{
    const string text = envString(name, "");
    if(text.empty()) return fallback;
    size_t used = 0;
    int64_t value = 0;
    try { value = stoll(text, &used); } catch(const exception&) { used = 0; }
    if(used != text.size() || value < min || value > max)
    {
        throw runtime_error(string(name) + "=" + text + " must be an integer from " +
                            to_string(min) + " to " + to_string(max));
    }
    return value;
}

bool envBool(const char* name, bool fallback)
{
    const string text = envString(name, "");
    if(text.empty()) return fallback;
    if(text == "1" || text == "true") return true;
    if(text == "0" || text == "false") return false;
    throw runtime_error(string(name) + " must be true or false");
}

vector<pair<string, string>> parseNodeList(const string& text)
{
    vector<pair<string, string>> nodes;
    set<string> names;
    size_t start = 0;
    while(start < text.size())
    {
        const size_t end = min(text.find(',', start), text.size());
        const string item = text.substr(start, end - start);
        const size_t eq = item.find('=');
        if(eq == string::npos || eq == 0 || eq + 1 == item.size() ||
           !names.insert(item.substr(0, eq)).second)
        {
            throw runtime_error("invalid or duplicate node '" + item +
                                "', expected name=host:port");
        }
        nodes.emplace_back(item.substr(0, eq), item.substr(eq + 1));
        start = end + 1;
    }
    return nodes;
}

CoordinatorConfig CoordinatorConfig::fromEnv()
{
    const int64_t day = 24 * 3600;
    CoordinatorConfig c;
    c.nodes = parseNodeList(envString(
        "NODES", "Node1=localhost:50061,Node2=localhost:50062,Node3=localhost:50063"));
    c.metadataPath = envString("METADATA_DB", "metadata.db");
    c.replicationFactor = envInt("REPLICATION_FACTOR", c.replicationFactor, 1, 16);
    c.writeQuorum = envInt("WRITE_QUORUM", min(2, c.replicationFactor), 1,
                           c.replicationFactor);
    c.virtualNodes = envInt("VIRTUAL_NODES", c.virtualNodes, 1, 10000);
    c.chunkSize = envInt("CHUNK_SIZE_BYTES", c.chunkSize, 1, 32 << 20);
    c.maxFileSize = envInt("MAX_FILE_SIZE_BYTES", c.maxFileSize, 1, int64_t{1} << 40);
    c.cacheBytes = envInt("CACHE_MAX_BYTES", c.cacheBytes, 0, int64_t{1} << 40);
    c.heartbeatInterval = ms(envInt("HEARTBEAT_INTERVAL_MS", 1000, 10, 3600000));
    c.heartbeatTimeout = ms(envInt("HEARTBEAT_TIMEOUT_MS", 500, 10, 60000));
    c.heartbeatMaxMisses = envInt("HEARTBEAT_MAX_MISSES", 3, 1, 1000);
    c.readRounds = envInt("READ_ROUNDS", c.readRounds, 1, 20);
    c.retryBackoff = ms(envInt("RETRY_BACKOFF_MS", 50, 1, 10000));
    c.maintenanceInterval = ms(envInt("MAINTENANCE_INTERVAL_MS", 5000, 10, 3600000));
    c.scrubInterval = chrono::seconds(envInt("SCRUB_INTERVAL_SECONDS", 3600, 0, 365 * day));
    c.orphanGraceSeconds = envInt("ORPHAN_GRACE_SECONDS", 600, 0, 365 * day);
    c.recoveryParallelism = envInt("RECOVERY_PARALLELISM", 4, 1, 64);
    return c;
}
