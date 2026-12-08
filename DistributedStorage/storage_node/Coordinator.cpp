#include "Coordinator.h"

#include "FilenameValidator.h"
#include "Log.h"
#include "Murmur3.h"

#include <algorithm>
#include <ctime>
#include <future>

using namespace std;
using Clock = chrono::steady_clock;
using State = HeartbeatManager::State;
using Result = NodeClient::Result;
using Code = BlobError::Code;

namespace
{
bool contains(const vector<string>& list, const string& item)
{
    return find(list.begin(), list.end(), item) != list.end();
}

bool sameSet(vector<string> a, vector<string> b)
{
    sort(a.begin(), a.end());
    sort(b.begin(), b.end());
    return a == b;
}

void addUnique(vector<string>& list, const vector<string>& items)
{
    for(const auto& item : items)
    {
        if(!contains(list, item)) list.push_back(item);
    }
}

string utcNow()
{
    const time_t now = time(nullptr);
    tm utc{};
    gmtime_r(&now, &utc);
    char buffer[32];
    strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M:%S", &utc);
    return buffer;
}

int64_t millisSince(Clock::time_point start)
{
    return chrono::duration_cast<chrono::milliseconds>(Clock::now() - start).count();
}

void add(Coordinator::RepairReport& total, const Coordinator::RepairReport& part)
{
    total.chunksChecked += part.chunksChecked;
    total.chunksCopied += part.chunksCopied;
    total.corruptFound += part.corruptFound;
    total.corruptRepaired += part.corruptRepaired;
    total.orphansRemoved += part.orphansRemoved;
    total.complete = total.complete && part.complete;
}
}

// ---------------------------------------------------------------------------
// Lifecycle and membership
// ---------------------------------------------------------------------------

Coordinator::Coordinator(CoordinatorConfig c, const NodeClientFactory& factory)
    : config(std::move(c)), factory(factory), metadataManager(config.metadataPath),
      cache(static_cast<size_t>(config.cacheBytes)), ring(config.virtualNodes),
      heartbeat(
          config.heartbeatInterval, config.heartbeatMaxMisses,
          [this](const string& node, string& instance) {
              Client target = client(node);
              return target && target->ping(instance);
          },
          [this](const string& node, HeartbeatManager::Return reason) {
              onNodeReturned(node, reason);
          },
          [this](const string&) { counters.nodeFailures++; })
{
    // The configured list seeds a new cluster. Afterwards the persisted
    // membership wins, so nodes added or removed at runtime stay that way;
    // only addresses are refreshed from the configuration.
    vector<NodeRecord> records = metadataManager.loadNodes();
    const bool fresh = records.empty();
    for(const auto& [name, address] : config.nodes)
    {
        auto known = find_if(records.begin(), records.end(),
                             [&, n = name](const NodeRecord& r) { return r.name == n; });
        if(known != records.end() && known->address != address)
        {
            known->address = address;
            metadataManager.saveNode(*known);
        }
        else if(fresh)
        {
            records.push_back({name, address, false});
            metadataManager.saveNode(records.back());
        }
    }
    for(const auto& record : records)
    {
        members[record.name] = {record, factory(record.name, record.address)};
        if(record.draining) rebalanceNeeded = true;
        else ring.addNode(record.name);
        heartbeat.addNode(record.name);
    }
}

Coordinator::~Coordinator() { stop(); }

void Coordinator::start()
{
    heartbeat.tick(); // know who is reachable before serving the first request
    heartbeat.start();
    maintenanceThread = thread([this] { maintenanceLoop(); });
    if(config.scrubInterval.count() > 0)
    {
        scrubThread = thread([this] { scrubLoop(); });
    }
}

void Coordinator::stop()
{
    {
        lock_guard lock(workMutex);
        stopping = true;
    }
    workSignal.notify_all();
    heartbeat.stop();
    if(maintenanceThread.joinable()) maintenanceThread.join();
    if(scrubThread.joinable()) scrubThread.join();
}

bool Coordinator::isStopping() const
{
    lock_guard lock(workMutex);
    return stopping;
}

Coordinator::Client Coordinator::client(const string& node) const
{
    shared_lock lock(nodesMutex);
    auto it = members.find(node);
    return it == members.end() ? nullptr : it->second.client;
}

vector<string> Coordinator::desiredNodes(const string& chunkId) const
{
    return ring.getNodes(chunkId, static_cast<size_t>(config.replicationFactor));
}

void Coordinator::addNode(const string& name, const string& address)
{
    if(name.empty() || name.size() > 64 ||
       !all_of(name.begin(), name.end(), [](unsigned char c) {
           return isalnum(c) || c == '-' || c == '_';
       }))
    {
        throw BlobError(Code::InvalidArgument,
                        "node name must be 1-64 letters, digits, '-' or '_'");
    }
    lock_guard change(membershipChange);
    if(client(name))
    {
        throw BlobError(Code::Conflict, name + " is already a member");
    }
    NodeRecord record{name, address, false};
    Client added = factory(name, address);
    string instance;
    bool reachable = false;
    for(int i = 0; i < 5 && !(reachable = added->ping(instance)); ++i)
    {
        this_thread::sleep_for(config.retryBackoff * (1 << i));
    }
    if(!reachable)
    {
        throw BlobError(Code::Unavailable, "no node " + name + " answers at " + address);
    }

    metadataManager.saveNode(record);
    {
        unique_lock lock(nodesMutex);
        members[name] = {record, added};
    }
    heartbeat.addNode(name);
    ring.addNode(name);
    logInfo("added " + name + " at " + address + ", rebalancing");
    {
        lock_guard lock(workMutex);
        rebalanceNeeded = true;
    }
    workSignal.notify_all();
}

void Coordinator::removeNode(const string& name)
{
    lock_guard change(membershipChange);
    NodeRecord record;
    {
        shared_lock lock(nodesMutex);
        auto it = members.find(name);
        if(it == members.end()) throw BlobError(Code::NotFound, "unknown node " + name);
        record = it->second.record;
    }
    if(record.draining) return;
    if(static_cast<int>(ring.size()) - 1 < config.writeQuorum)
    {
        throw BlobError(Code::Conflict,
                        "removing " + name + " would leave fewer nodes than the write quorum");
    }
    record.draining = true;
    metadataManager.saveNode(record);
    {
        unique_lock lock(nodesMutex);
        members[name].record.draining = true;
    }
    ring.removeNode(name);
    logInfo("draining " + name);
    {
        lock_guard lock(workMutex);
        rebalanceNeeded = true;
    }
    workSignal.notify_all();
}

vector<Coordinator::NodeStatus> Coordinator::nodesStatus() const
{
    map<string, int64_t> replicaCount;
    for(const auto& chunk : metadataManager.allChunks())
    {
        for(const auto& node : chunk.nodes) replicaCount[node]++;
    }
    const auto beats = heartbeat.snapshot();

    vector<NodeStatus> result;
    shared_lock lock(nodesMutex);
    lock_guard work(workMutex);
    for(const auto& [name, member] : members)
    {
        NodeStatus status;
        status.record = member.record;
        if(auto it = beats.find(name); it != beats.end()) status.heartbeat = it->second;
        status.recovering = recovering.count(name) || pendingRecoveries.count(name);
        if(auto it = lastRecoveries.find(name); it != lastRecoveries.end())
        {
            status.lastRecoveryMs = it->second.ms;
            status.lastRecoveryChunks = it->second.chunks;
        }
        status.chunks = replicaCount[name];
        result.push_back(status);
    }
    return result;
}

// ---------------------------------------------------------------------------
// Locks and pins
// ---------------------------------------------------------------------------

mutex& Coordinator::chunkLock(const string& chunkId)
{
    return chunkLocks[stableHash(chunkId) % chunkLocks.size()];
}

void Coordinator::pin(const string& chunkId)
{
    lock_guard lock(pinMutex);
    pins[chunkId]++;
}

void Coordinator::unpin(const string& chunkId)
{
    lock_guard lock(pinMutex);
    auto it = pins.find(chunkId);
    if(--it->second == 0) pins.erase(it);
}

bool Coordinator::isPinned(const string& chunkId)
{
    lock_guard lock(pinMutex);
    return pins.count(chunkId) > 0;
}

// ---------------------------------------------------------------------------
// Upload
// ---------------------------------------------------------------------------

unique_ptr<Coordinator::Upload> Coordinator::beginUpload(const string& filename)
{
    if(const string error = filenameError(filename); !error.empty())
    {
        throw BlobError(Code::InvalidArgument, error);
    }
    return unique_ptr<Upload>(new Upload(*this, filename));
}

Coordinator::Upload::Upload(Coordinator& owner, string filename)
    : owner(owner), fileId(fileIdFor(filename))
{
    file.filename = std::move(filename);
}

void Coordinator::Upload::append(string_view data)
{
    if(static_cast<int64_t>(data.size()) > owner.config.maxFileSize - file.size)
    {
        throw BlobError(Code::TooLarge, "file is larger than the limit of " +
                                            to_string(owner.config.maxFileSize) + " bytes");
    }
    file.size += static_cast<int64_t>(data.size());
    hash.update(data);
    const size_t chunkSize = static_cast<size_t>(owner.config.chunkSize);
    while(!data.empty())
    {
        const size_t take = min(chunkSize - buffer.size(), data.size());
        buffer.append(data.substr(0, take));
        data.remove_prefix(take);
        if(buffer.size() == chunkSize) flush();
    }
}

void Coordinator::Upload::flush()
{
    ChunkInfo chunk;
    chunk.size = static_cast<int64_t>(buffer.size());
    chunk.sha256 = ChecksumManager::sha256(buffer);
    chunk.id = makeChunkId(fileId, static_cast<int>(file.chunks.size()), chunk.sha256);

    owner.pin(chunk.id);
    pinned.push_back(chunk.id);
    file.chunks.push_back(chunk);
    // `nodes` is filled even if the quorum is missed, so the destructor knows
    // which replicas to remove.
    owner.storeChunk(chunk, buffer, file.chunks.back().nodes);
    buffer.clear();
}

FileMetadata Coordinator::Upload::commit(const string& expectedSha256)
{
    if(!buffer.empty()) flush();
    file.checksum = hash.finish();
    if(!expectedSha256.empty() && expectedSha256 != file.checksum)
    {
        throw BlobError(Code::InvalidArgument,
                        "upload is corrupted or incomplete: SHA-256 mismatch");
    }
    file.timestamp = utcNow();

    const vector<ChunkInfo> replaced = owner.metadataManager.commitFile(file);
    committed = true;
    for(const auto& id : pinned) owner.unpin(id);
    pinned.clear();

    owner.counters.uploads++;
    owner.collectGarbage(replaced);
    // Written with fewer replicas than wanted, or to stand-in nodes.
    for(const auto& chunk : file.chunks)
    {
        if(!sameSet(chunk.nodes, owner.desiredNodes(chunk.id)))
        {
            owner.scheduleRepair(chunk.id);
        }
    }
    return file;
}

Coordinator::Upload::~Upload()
{
    for(const auto& id : pinned) owner.unpin(id);
    if(committed) return;
    try
    {
        for(const auto& chunk : file.chunks)
        {
            for(const auto& node : chunk.nodes) owner.removeIfDead(chunk.id, node);
        }
    }
    catch(const exception& e)
    {
        logError(string("cleanup of an aborted upload failed: ") + e.what());
    }
}

void Coordinator::storeChunk(const ChunkInfo& chunk, const string& data,
                             vector<string>& written)
{
    lock_guard lock(chunkLock(chunk.id));

    // Nodes that are DOWN are skipped; the next ones on the ring stand in.
    vector<string> candidates = ring.getPreferenceList(chunk.id);
    const size_t wanted = min(candidates.size(), static_cast<size_t>(config.replicationFactor));
    candidates.erase(remove_if(candidates.begin(), candidates.end(),
                               [this](const string& n) { return !isAlive(n); }),
                     candidates.end());

    for(size_t next = 0; written.size() < wanted && next < candidates.size();)
    {
        vector<pair<string, future<Result>>> writes;
        while(next < candidates.size() && written.size() + writes.size() < wanted)
        {
            const string node = candidates[next++];
            writes.emplace_back(node, async(launch::async, [this, node, &chunk, &data] {
                Client target = client(node);
                return target ? target->putChunk(chunk.id, data, chunk.sha256)
                              : Result::Unavailable;
            }));
        }
        for(auto& [node, write] : writes)
        {
            const Result result = write.get();
            if(result == Result::Ok) written.push_back(node);
            else if(result == Result::Unavailable) heartbeat.reportFailure(node);
        }
    }
    const size_t quorum = static_cast<size_t>(config.writeQuorum);
    if(written.size() < quorum)
    {
        throw BlobError(Code::Unavailable,
                        "only " + to_string(written.size()) + " of the required " +
                            to_string(quorum) + " replicas could be written");
    }
}

// ---------------------------------------------------------------------------
// Download
// ---------------------------------------------------------------------------

FileMetadata Coordinator::getFileMetadata(const string& filename) const
{
    auto file = metadataManager.getMetadata(filename);
    if(!file) throw BlobError(Code::NotFound, "file not found");
    return *file;
}

unique_ptr<Coordinator::Download> Coordinator::openDownload(const string& filename)
{
    for(;;)
    {
        auto session = unique_ptr<Download>(new Download(*this, getFileMetadata(filename)));
        for(const auto& chunk : session->file.chunks) pin(chunk.id);
        // The pins only protect us if the version was still current after they
        // were set; otherwise its chunks may already be gone.
        if(metadataManager.currentVersion(filename) == session->file.version)
        {
            counters.downloads++;
            return session;
        }
    }
}

Coordinator::Download::~Download()
{
    for(const auto& chunk : file.chunks) owner.unpin(chunk.id);
}

LRUCache::Value Coordinator::Download::readChunk(size_t index)
{
    return owner.readChunk(file.chunks.at(index));
}

LRUCache::Value Coordinator::readChunk(ChunkInfo chunk)
{
    if(LRUCache::Value hit = cache.get(chunk.id))
    {
        counters.cacheHits++;
        return hit;
    }
    counters.cacheMisses++;

    bool badReplica = false;
    bool unreachable = false;
    for(int round = 0; round < config.readRounds; ++round)
    {
        if(round > 0)
        {
            this_thread::sleep_for(config.retryBackoff * (1 << (round - 1)));
            // The replicas may have been moved by a rebalance.
            if(auto current = metadataManager.getChunk(chunk.id)) chunk = *current;
        }
        // Healthy replicas first (rotated to spread load), then suspects, then
        // nodes that are not recorded but may have the chunk.
        vector<string> recorded = chunk.nodes;
        if(!recorded.empty())
        {
            rotate(recorded.begin(), recorded.begin() + (readRotation++ % recorded.size()),
                   recorded.end());
            stable_partition(recorded.begin(), recorded.end(), [this](const string& n) {
                return heartbeat.getState(n) == State::Up;
            });
        }
        vector<string> candidates = recorded;
        addUnique(candidates, ring.getPreferenceList(chunk.id));

        for(const auto& node : candidates)
        {
            Client target = isAlive(node) ? client(node) : nullptr;
            if(!target)
            {
                unreachable = true;
                continue;
            }
            string data;
            const Result result = target->getChunk(chunk.id, data);
            if(result == Result::Ok && ChecksumManager::verify(data, chunk.sha256))
            {
                if(badReplica || unreachable) counters.replicaFallbacks++;
                if(badReplica) scheduleRepair(chunk.id);
                auto value = make_shared<const string>(std::move(data));
                // Inserting after a concurrent delete wastes a little memory
                // but cannot serve stale data: the ID fixes the content, and
                // every read starts from the metadata.
                cache.put(chunk.id, value);
                return value;
            }
            if(result == Result::Unavailable)
            {
                unreachable = true;
                heartbeat.reportFailure(node);
            }
            else if(contains(chunk.nodes, node))
            {
                logWarn("replica of " + chunk.id + " on " + node +
                        (result == Result::Ok ? " is corrupted" : " is missing or unreadable"));
                badReplica = true;
            }
        }
    }
    scheduleRepair(chunk.id);
    if(unreachable)
    {
        throw BlobError(Code::Unavailable, "no reachable node has an intact replica of chunk " + chunk.id);
    }
    throw BlobError(Code::DataLoss, "every replica of chunk " + chunk.id + " is missing or corrupted");
}

// ---------------------------------------------------------------------------
// Delete and garbage collection
// ---------------------------------------------------------------------------

void Coordinator::deleteFile(const string& filename)
{
    auto removed = metadataManager.removeFile(filename);
    if(!removed) throw BlobError(Code::NotFound, "file not found");
    counters.deletes++;
    collectGarbage(removed->chunks);
}

// Frees the chunks' cache entries and replicas. What cannot be deleted now (the
// node is not UP, or a reader still uses the chunk) stays tombstoned and is
// retried by the maintenance thread and by node recovery.
void Coordinator::collectGarbage(const vector<ChunkInfo>& chunks)
{
    for(const auto& chunk : chunks)
    {
        cache.erase(chunk.id);
        for(const auto& node : chunk.nodes)
        {
            if(heartbeat.getState(node) == State::Up) removeIfDead(chunk.id, node);
        }
    }
}

Coordinator::Removal Coordinator::removeIfDead(const string& chunkId, const string& node)
{
    lock_guard lock(chunkLock(chunkId));
    // The order matters. An upload pins, stores under this lock, makes the
    // chunk live, then unpins: "not pinned, then not live" rules it out. A
    // download pins and then re-checks the version, so one that pinned after
    // our second look sees that the file is gone.
    if(isPinned(chunkId)) return Removal::InUse;
    if(metadataManager.isLive(chunkId)) return Removal::InUse;
    if(isPinned(chunkId)) return Removal::InUse;

    Client target = isAlive(node) ? client(node) : nullptr;
    if(!target) return Removal::Failed;
    const Result result = target->deleteChunk(chunkId);
    if(result != Result::Ok && result != Result::NotFound)
    {
        if(result == Result::Unavailable) heartbeat.reportFailure(node);
        return Removal::Failed;
    }
    metadataManager.clearTombstone(chunkId, node);
    return Removal::Removed;
}

void Coordinator::drainTombstones(const string& node)
{
    for(const auto& id : metadataManager.tombstones(node))
    {
        if(isStopping() || removeIfDead(id, node) == Removal::Failed) return;
    }
}

bool Coordinator::removeOrphans(const string& node,
                                const vector<NodeClient::Entry>& inventory,
                                int64_t graceSeconds, RepairReport& report)
{
    bool complete = true;
    for(const auto& entry : inventory)
    {
        if(isStopping()) return false;
        if(metadataManager.isLive(entry.id)) continue;
        // Known deletions are applied at once. Chunks we know nothing about
        // get a grace period first.
        const bool deleted = metadataManager.hasTombstone(entry.id, node);
        if(!deleted && entry.ageSeconds < graceSeconds) continue;

        const Removal removal = removeIfDead(entry.id, node);
        if(removal == Removal::Removed)
        {
            report.orphansRemoved++;
            counters.orphansRemoved++;
        }
        else if(removal == Removal::Failed) complete = false;
    }
    return complete;
}

// ---------------------------------------------------------------------------
// Repair: used by recovery, rebalancing, read repair and the scrubber
// ---------------------------------------------------------------------------

// Verifies every replica of the chunk on disk, re-creates missing or corrupted
// ones on the nodes that should have it and, once all of those are intact,
// drops replicas from nodes that should not.
Coordinator::Health Coordinator::ensureChunk(const string& chunkId,
                                             const vector<string>& alsoCheck,
                                             RepairReport& report)
{
    lock_guard lock(chunkLock(chunkId));
    const auto chunk = metadataManager.getChunk(chunkId);
    if(!chunk) return Health::Gone;
    report.chunksChecked++;

    const vector<string> desired = desiredNodes(chunkId);
    vector<string> nodes = desired;
    addUnique(nodes, chunk->nodes);
    addUnique(nodes, alsoCheck);

    enum class Copy { Good, Corrupt, Missing, Unknown };
    map<string, Copy> copies;
    for(const auto& node : nodes)
    {
        Copy& copy = copies[node] = Copy::Unknown;
        Client target = isAlive(node) ? client(node) : nullptr;
        if(!target) continue;
        string actual;
        const Result result = target->checksumChunk(chunkId, actual);
        if(result == Result::Ok) copy = actual == chunk->sha256 ? Copy::Good : Copy::Corrupt;
        else if(result == Result::NotFound) copy = Copy::Missing;
        else if(result == Result::Unavailable) heartbeat.reportFailure(node);

        if(copy == Copy::Corrupt)
        {
            logWarn("corrupted replica of " + chunkId + " on " + node);
            report.corruptFound++;
            counters.corruptionsDetected++;
        }
    }

    string data;
    auto loadIntactCopy = [&] {
        for(const auto& node : nodes)
        {
            Client source = copies[node] == Copy::Good ? client(node) : nullptr;
            if(source && source->getChunk(chunkId, data) == Result::Ok &&
               ChecksumManager::verify(data, chunk->sha256))
            {
                return true;
            }
        }
        return false;
    };

    const bool haveSource = any_of(copies.begin(), copies.end(), [](const auto& c) {
        return c.second == Copy::Good;
    });
    vector<string> created;
    bool loaded = false;
    for(const auto& node : desired)
    {
        const Copy before = copies[node];
        if(before != Copy::Missing && before != Copy::Corrupt) continue;
        if(!loaded && !(loaded = loadIntactCopy()))
        {
            logError("no intact reachable replica of " + chunkId + " to repair from");
            break;
        }
        Client target = client(node);
        if(!target || target->putChunk(chunkId, data, chunk->sha256) != Result::Ok) continue;
        copies[node] = Copy::Good;
        if(before == Copy::Corrupt)
        {
            report.corruptRepaired++;
            counters.corruptionsRepaired++;
        }
        else
        {
            created.push_back(node);
            report.chunksCopied++;
        }
    }

    bool placed = true;
    Health health = Health::Complete;
    auto unfinished = [&](bool nodeIsAlive) {
        if(nodeIsAlive) health = Health::Incomplete;
        else if(health == Health::Complete) health = Health::Waiting;
    };
    for(const auto& node : desired)
    {
        if(copies[node] == Copy::Good) continue;
        placed = false;
        // Without a source, retrying is pointless until a node returns.
        unfinished(isAlive(node) && (haveSource || copies[node] == Copy::Unknown));
    }
    vector<string> holders;
    for(const auto& node : nodes)
    {
        Copy copy = copies[node];
        if(placed && !contains(desired, node) && copy != Copy::Missing)
        {
            Client target = client(node);
            const bool leaving = !target || !ring.hasNode(node);
            if(copy != Copy::Unknown && target)
            {
                const Result result = target->deleteChunk(chunkId);
                if(result == Result::Ok || result == Result::NotFound) copy = Copy::Missing;
            }
            // A dead node that is being removed will not come back for it.
            if(copy == Copy::Unknown && leaving) copy = Copy::Missing;
            if(copy != Copy::Missing) unfinished(isAlive(node));
        }
        // An unreachable node is still believed to have what we recorded.
        if(copy == Copy::Good || copy == Copy::Corrupt ||
           (copy == Copy::Unknown && contains(chunk->nodes, node)))
        {
            holders.push_back(node);
        }
    }
    if(!sameSet(holders, chunk->nodes) && !metadataManager.setChunkNodes(chunkId, holders))
    {
        // Deleted while we copied. Its tombstones do not cover new replicas.
        if(!isPinned(chunkId))
        {
            for(const auto& node : created)
            {
                if(Client target = client(node)) target->deleteChunk(chunkId);
            }
        }
        return Health::Gone;
    }
    return health;
}

Coordinator::RepairReport Coordinator::ensureChunks(const vector<string>& chunkIds,
                                                    const vector<string>& alsoCheck)
{
    atomic<size_t> next{0};
    auto work = [&] {
        RepairReport part;
        for(size_t i; (i = next++) < chunkIds.size();)
        {
            if(isStopping())
            {
                part.complete = false;
                break;
            }
            if(ensureChunk(chunkIds[i], alsoCheck, part) == Health::Incomplete)
            {
                part.complete = false;
            }
        }
        return part;
    };
    const size_t count = min(chunkIds.size(), static_cast<size_t>(config.recoveryParallelism));
    vector<future<RepairReport>> workers;
    for(size_t i = 0; i < count; ++i) workers.push_back(async(launch::async, work));
    RepairReport total;
    for(auto& worker : workers) add(total, worker.get());
    return total;
}

Coordinator::RepairReport Coordinator::recoverNode(const string& name)
{
    Client target = client(name);
    if(!target) throw BlobError(Code::NotFound, "unknown node " + name);
    string instance;
    if(!target->ping(instance))
    {
        throw BlobError(Code::Unavailable, name + " does not answer");
    }
    heartbeat.tick(); // let the failure detector see it as UP right away
    {
        // This call replaces the automatic recovery the tick may have queued.
        lock_guard lock(workMutex);
        pendingRecoveries.erase(name);
    }
    return recover(name, {Clock::now(), true});
}

Coordinator::RepairReport Coordinator::recover(const string& name, PendingRecovery info)
{
    {
        lock_guard lock(workMutex);
        recovering.insert(name);
    }
    struct Finish
    {
        Coordinator& c;
        const string& name;
        ~Finish()
        {
            lock_guard lock(c.workMutex);
            c.recovering.erase(c.recovering.find(name));
        }
    } finish{*this, name};

    RepairReport report;
    vector<NodeClient::Entry> inventory;
    Client target = client(name);
    if(!target || target->listChunks(inventory) != Result::Ok)
    {
        report.complete = false;
        return report;
    }
    drainTombstones(name);
    const bool clean = removeOrphans(name, inventory, config.orphanGraceSeconds, report);

    unordered_map<string, int64_t> present;
    for(const auto& entry : inventory) present[entry.id] = entry.size;
    vector<string> todo;
    for(const auto& chunk : metadataManager.allChunks())
    {
        const vector<string> desired = desiredNodes(chunk.id);
        const auto it = present.find(chunk.id);
        const bool has = it != present.end() && it->second == chunk.size;
        const bool recorded = contains(chunk.nodes, name);
        const bool expected = contains(desired, name);
        if((has || recorded || expected) &&
           (!has || !recorded || !expected || !sameSet(chunk.nodes, desired)))
        {
            todo.push_back(chunk.id);
        }
    }
    add(report, ensureChunks(todo, {name}));
    report.complete = report.complete && clean;
    report.durationMs = millisSince(info.since);
    counters.chunksRecovered += report.chunksCopied;
    if(info.count && report.complete)
    {
        counters.nodeRecoveries++;
        lock_guard lock(workMutex);
        lastRecoveries[name] = {report.durationMs, info.copied + report.chunksCopied};
    }
    logInfo("recovery of " + name + (report.complete ? " complete: " : " incomplete: ") +
            to_string(report.chunksCopied) + " chunks copied, " +
            to_string(report.corruptRepaired) + " repaired, " +
            to_string(report.orphansRemoved) + " orphans removed in " +
            to_string(report.durationMs) + " ms");
    return report;
}

Coordinator::RepairReport Coordinator::scrub()
{
    lock_guard single(scrubMutex);
    const auto start = Clock::now();
    RepairReport report;
    vector<string> stray;
    for(const auto& node : nodesStatus())
    {
        const string& name = node.record.name;
        vector<NodeClient::Entry> inventory;
        Client target = isAlive(name) ? client(name) : nullptr;
        if(!target || target->listChunks(inventory) != Result::Ok)
        {
            report.complete = false;
            continue;
        }
        drainTombstones(name);
        if(!removeOrphans(name, inventory, config.orphanGraceSeconds, report))
        {
            report.complete = false;
        }
        // Live chunks on nodes where nobody expects them.
        stray.clear();
        for(const auto& entry : inventory)
        {
            auto chunk = metadataManager.getChunk(entry.id);
            if(chunk && !contains(chunk->nodes, name)) stray.push_back(entry.id);
        }
        RepairReport strays = ensureChunks(stray, {name});
        strays.chunksChecked = 0; // counted in the full pass below
        add(report, strays);
    }
    vector<string> ids;
    for(const auto& chunk : metadataManager.allChunks()) ids.push_back(chunk.id);
    add(report, ensureChunks(ids, {}));
    report.durationMs = millisSince(start);
    counters.chunksRecovered += report.chunksCopied;
    counters.scrubRuns++;
    logInfo("scrub: " + to_string(report.chunksChecked) + " chunks checked, " +
            to_string(report.corruptFound) + " corrupted replicas found, " +
            to_string(report.corruptRepaired) + " repaired, " +
            to_string(report.chunksCopied) + " copied, " +
            to_string(report.orphansRemoved) + " orphans removed");
    return report;
}

void Coordinator::resetCluster()
{
    metadataManager.clear();
    cache.clear();
    RepairReport report;
    for(const auto& node : nodesStatus())
    {
        const string& name = node.record.name;
        vector<NodeClient::Entry> inventory;
        Client target = isAlive(name) ? client(name) : nullptr;
        // Unreachable nodes are cleaned through their tombstones later.
        if(target && target->listChunks(inventory) == Result::Ok)
        {
            removeOrphans(name, inventory, 0, report);
            drainTombstones(name);
        }
    }
    counters.reset();
    logInfo("cluster reset");
}

// ---------------------------------------------------------------------------
// Background threads
// ---------------------------------------------------------------------------

void Coordinator::onNodeReturned(const string& node, HeartbeatManager::Return reason)
{
    {
        lock_guard lock(workMutex);
        // After a coordinator start every node is reconciled, but that is not a
        // node recovery and is not reported as one.
        const bool count = reason != HeartbeatManager::Return::FirstContact;
        pendingRecoveries[node] = {Clock::now(), count};
    }
    workSignal.notify_all();
}

void Coordinator::scheduleRepair(const string& chunkId)
{
    {
        lock_guard lock(workMutex);
        pendingRepairs.insert(chunkId);
    }
    workSignal.notify_all();
}

// Moves only chunks whose owners changed. Reads keep working meanwhile because
// they follow the recorded locations, and an old replica is dropped only after
// all new owners have a verified copy.
void Coordinator::rebalance()
{
    const auto start = Clock::now();
    vector<string> moves;
    for(const auto& chunk : metadataManager.allChunks())
    {
        const vector<string> desired = desiredNodes(chunk.id);
        if(!sameSet(chunk.nodes, desired)) moves.push_back(chunk.id);
    }
    const RepairReport report = ensureChunks(moves, {});
    counters.chunksRebalanced += report.chunksCopied;
    if(!moves.empty())
    {
        logInfo("rebalance: " + to_string(moves.size()) + " of " +
                to_string(metadataManager.totals().chunks) + " chunks affected, " +
                to_string(report.chunksCopied) + " replicas copied in " +
                to_string(millisSince(start)) + " ms");
    }

    bool draining = false;
    for(const auto& node : nodesStatus())
    {
        if(!node.record.draining) continue;
        const string& name = node.record.name;
        if(node.chunks > 0)
        {
            draining = true;
            continue;
        }
        if(heartbeat.getState(name) == State::Up) drainTombstones(name);
        lock_guard change(membershipChange);
        metadataManager.forgetNode(name);
        heartbeat.removeNode(name);
        unique_lock lock(nodesMutex);
        members.erase(name);
        logInfo("removed " + name);
    }
    // What is still missing on nodes that are DOWN is left to their recovery.
    if(draining || !report.complete)
    {
        lock_guard lock(workMutex);
        rebalanceNeeded = true;
    }
}

void Coordinator::maintenanceLoop()
{
    auto nextRetry = Clock::now();
    map<string, PendingRecovery> retryRecoveries;
    set<string> retryRepairs;
    bool retryRebalance = false;

    for(;;)
    {
        map<string, PendingRecovery> recoveries;
        set<string> repairs;
        bool rebalanceNow = false;
        {
            unique_lock lock(workMutex);
            workSignal.wait_until(lock, nextRetry, [this] {
                return stopping || !pendingRecoveries.empty() ||
                       !pendingRepairs.empty() || rebalanceNeeded;
            });
            if(stopping) return;
            recoveries = pendingRecoveries;
            repairs.swap(pendingRepairs);
            swap(rebalanceNow, rebalanceNeeded);
        }
        const bool periodic = Clock::now() >= nextRetry;
        if(periodic)
        {
            nextRetry = Clock::now() + config.maintenanceInterval;
            recoveries.insert(retryRecoveries.begin(), retryRecoveries.end());
            retryRecoveries.clear();
            repairs.merge(retryRepairs);
            retryRepairs.clear();
            rebalanceNow = rebalanceNow || retryRebalance;
            retryRebalance = false;
        }

        try
        {
            for(const auto& [node, info] : recoveries)
            {
                const RepairReport report = recover(node, info);
                {
                    // Keep a newer request that arrived while we worked.
                    lock_guard lock(workMutex);
                    auto it = pendingRecoveries.find(node);
                    if(it != pendingRecoveries.end() && it->second.since == info.since)
                    {
                        pendingRecoveries.erase(it);
                    }
                }
                // If the node failed again its next return triggers recovery.
                if(!report.complete && isAlive(node))
                {
                    retryRecoveries[node] = {info.since, info.count,
                                             info.copied + report.chunksCopied};
                }
            }
            for(const auto& id : repairs)
            {
                RepairReport report;
                if(ensureChunk(id, {}, report) == Health::Incomplete) retryRepairs.insert(id);
                counters.chunksRecovered += report.chunksCopied;
            }
            if(rebalanceNow)
            {
                rebalance();
                lock_guard lock(workMutex);
                retryRebalance = rebalanceNeeded; // retry later, do not spin
                rebalanceNeeded = false;
            }
            if(periodic)
            {
                for(const auto& node : nodesStatus())
                {
                    if(node.heartbeat.state == State::Up) drainTombstones(node.record.name);
                }
            }
        }
        catch(const exception& e)
        {
            logError(string("maintenance: ") + e.what());
            // Do not spin on a persistent error: retry with the next interval.
            retryRecoveries.insert(recoveries.begin(), recoveries.end());
            retryRepairs.merge(repairs);
            retryRebalance = retryRebalance || rebalanceNow;
            lock_guard lock(workMutex);
            for(const auto& [node, info] : recoveries) pendingRecoveries.erase(node);
        }
    }
}

void Coordinator::scrubLoop()
{
    for(;;)
    {
        {
            unique_lock lock(workMutex);
            if(workSignal.wait_for(lock, config.scrubInterval, [this] { return stopping; }))
            {
                return;
            }
        }
        try
        {
            scrub();
        }
        catch(const exception& e)
        {
            logError(string("scrub: ") + e.what());
        }
    }
}
