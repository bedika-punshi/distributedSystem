#include "MetadataManager.h"

#include <sqlite3.h>

#include <algorithm>
#include <stdexcept>

using namespace std;

namespace
{
[[noreturn]] void fail(sqlite3* db, const string& what)
{
    throw runtime_error("metadata database: " + what + ": " +
                        (db ? sqlite3_errmsg(db) : "out of memory"));
}

void exec(sqlite3* db, const char* sql)
{
    if(sqlite3_exec(db, sql, nullptr, nullptr, nullptr) != SQLITE_OK)
    {
        fail(db, sql);
    }
}

// Prepared statement; parameters are bound in call order.
class Statement
{
public:
    Statement(sqlite3* db, const char* sql) : db(db)
    {
        if(sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK)
        {
            fail(db, sql);
        }
    }
    ~Statement() { sqlite3_finalize(stmt); }
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;

    template <typename... Args>
    void run(const Args&... args)
    {
        sqlite3_reset(stmt);
        int i = 0;
        (bind(++i, args), ...);
        if(sqlite3_step(stmt) != SQLITE_DONE)
        {
            fail(db, "write failed");
        }
    }

    bool next()
    {
        int rc = sqlite3_step(stmt);
        if(rc != SQLITE_ROW && rc != SQLITE_DONE)
        {
            fail(db, "read failed");
        }
        return rc == SQLITE_ROW;
    }
    int64_t integer(int column) { return sqlite3_column_int64(stmt, column); }
    string text(int column)
    {
        auto* p = reinterpret_cast<const char*>(sqlite3_column_text(stmt, column));
        return p ? string(p, sqlite3_column_bytes(stmt, column)) : string();
    }

private:
    void bind(int i, const string& value)
    {
        check(sqlite3_bind_text(stmt, i, value.data(),
                                static_cast<int>(value.size()),
                                SQLITE_TRANSIENT));
    }
    void bind(int i, int64_t value) { check(sqlite3_bind_int64(stmt, i, value)); }
    void check(int rc)
    {
        if(rc != SQLITE_OK) fail(db, "bind failed");
    }

    sqlite3* db;
    sqlite3_stmt* stmt = nullptr;
};

// Rolls back unless committed. `durable` transactions reach the disk before
// commit() returns. The others survive a process crash but may be lost on
// power failure, which is fine for replica locations: the scrubber re-derives
// them.
class Transaction
{
public:
    Transaction(sqlite3* db, bool durable) : db(db)
    {
        exec(db, durable ? "PRAGMA synchronous=FULL" : "PRAGMA synchronous=NORMAL");
        exec(db, "BEGIN IMMEDIATE");
    }
    ~Transaction()
    {
        if(!done) sqlite3_exec(db, "ROLLBACK", nullptr, nullptr, nullptr);
    }
    Transaction(const Transaction&) = delete;
    Transaction& operator=(const Transaction&) = delete;

    void commit()
    {
        exec(db, "COMMIT");
        done = true;
    }

private:
    sqlite3* db;
    bool done = false;
};

// Writes the tombstones for, and then deletes, the given chunks.
void retireChunks(sqlite3* db, const vector<ChunkInfo>& dead)
{
    Statement tombstone(db, "INSERT OR IGNORE INTO tombstones VALUES(?,?)");
    Statement dropNodes(db, "DELETE FROM chunk_nodes WHERE chunk_id=?");
    Statement dropChunk(db, "DELETE FROM chunks WHERE chunk_id=?");
    for(const auto& chunk : dead)
    {
        for(const auto& node : chunk.nodes)
        {
            tombstone.run(chunk.id, node);
        }
        dropNodes.run(chunk.id);
        dropChunk.run(chunk.id);
    }
}
}

void MetadataManager::CloseDb::operator()(sqlite3* db) const
{
    sqlite3_close(db);
}

MetadataManager::MetadataManager(const string& databasePath)
{
    sqlite3* raw = nullptr;
    int rc = sqlite3_open(databasePath.c_str(), &raw);
    db.reset(raw);
    if(rc != SQLITE_OK)
    {
        fail(raw, "cannot open " + databasePath);
    }
    exec(raw, "PRAGMA journal_mode=WAL");
    exec(raw,
         "CREATE TABLE IF NOT EXISTS files("
         "  filename TEXT PRIMARY KEY, size INTEGER NOT NULL,"
         "  checksum TEXT NOT NULL, timestamp TEXT NOT NULL,"
         "  version INTEGER NOT NULL) WITHOUT ROWID;"
         "CREATE TABLE IF NOT EXISTS chunks("
         "  chunk_id TEXT PRIMARY KEY, filename TEXT NOT NULL,"
         "  idx INTEGER NOT NULL, size INTEGER NOT NULL,"
         "  sha256 TEXT NOT NULL) WITHOUT ROWID;"
         "CREATE TABLE IF NOT EXISTS chunk_nodes("
         "  chunk_id TEXT NOT NULL, node TEXT NOT NULL,"
         "  PRIMARY KEY(chunk_id, node)) WITHOUT ROWID;"
         "CREATE TABLE IF NOT EXISTS tombstones("
         "  chunk_id TEXT NOT NULL, node TEXT NOT NULL,"
         "  PRIMARY KEY(chunk_id, node)) WITHOUT ROWID;"
         "CREATE TABLE IF NOT EXISTS nodes("
         "  name TEXT PRIMARY KEY, address TEXT NOT NULL,"
         "  draining INTEGER NOT NULL) WITHOUT ROWID;");
    load();
}

MetadataManager::~MetadataManager() = default;

void MetadataManager::load()
{
    Statement f(db.get(),
                "SELECT filename,size,checksum,timestamp,version FROM files");
    while(f.next())
    {
        files[f.text(0)] = {f.integer(1), f.text(2), f.text(3), f.integer(4), {}};
        totalBytes += f.integer(1);
        nextVersion = max(nextVersion, f.integer(4) + 1);
    }
    Statement c(db.get(), "SELECT chunk_id,filename,size,sha256 FROM chunks"
                          " ORDER BY filename, idx");
    while(c.next())
    {
        files.at(c.text(1)).chunkIds.push_back(c.text(0));
        chunks[c.text(0)] = {c.text(0), c.integer(2), c.text(3), {}};
    }
    Statement n(db.get(), "SELECT chunk_id,node FROM chunk_nodes");
    while(n.next())
    {
        chunks.at(n.text(0)).nodes.push_back(n.text(1));
    }
    Statement t(db.get(), "SELECT chunk_id,node FROM tombstones");
    while(t.next())
    {
        tombstonesByNode[t.text(1)].insert(t.text(0));
    }
}

vector<ChunkInfo> MetadataManager::commitFile(FileMetadata file)
{
    lock_guard writer(writeMutex);

    // Only writers modify the maps and we are the only writer, so reading them
    // here without the shared lock is safe.
    vector<ChunkInfo> replaced;
    auto old = files.find(file.filename);
    if(old != files.end())
    {
        set<string> reused;
        for(auto& chunk : file.chunks)
        {
            auto it = chunks.find(chunk.id);
            if(it == chunks.end()) continue;
            // Same content uploaded again: keep the known replicas too.
            reused.insert(chunk.id);
            for(const auto& node : it->second.nodes)
            {
                if(find(chunk.nodes.begin(), chunk.nodes.end(), node) ==
                   chunk.nodes.end())
                {
                    chunk.nodes.push_back(node);
                }
            }
        }
        for(const auto& id : old->second.chunkIds)
        {
            if(!reused.count(id)) replaced.push_back(chunks.at(id));
        }
    }
    file.version = nextVersion;

    Transaction tx(db.get(), true);
    retireChunks(db.get(), replaced);
    Statement(db.get(), "INSERT OR REPLACE INTO files VALUES(?,?,?,?,?)")
        .run(file.filename, file.size, file.checksum, file.timestamp,
             file.version);
    {
        Statement chunkRow(db.get(),
                           "INSERT OR REPLACE INTO chunks VALUES(?,?,?,?,?)");
        Statement nodeRow(db.get(), "INSERT OR IGNORE INTO chunk_nodes VALUES(?,?)");
        // The chunk is alive again: forget earlier deletions of the same ID.
        Statement revive(db.get(), "DELETE FROM tombstones WHERE chunk_id=?");
        int64_t index = 0;
        for(const auto& chunk : file.chunks)
        {
            chunkRow.run(chunk.id, file.filename, index++, chunk.size,
                         chunk.sha256);
            for(const auto& node : chunk.nodes) nodeRow.run(chunk.id, node);
            revive.run(chunk.id);
        }
    }
    tx.commit();

    unique_lock lock(mutex);
    ++nextVersion;
    if(old != files.end()) totalBytes -= old->second.size;
    totalBytes += file.size;
    for(const auto& chunk : replaced)
    {
        for(const auto& node : chunk.nodes)
        {
            tombstonesByNode[node].insert(chunk.id);
        }
        chunks.erase(chunk.id);
    }
    FileEntry entry{file.size, file.checksum, file.timestamp, file.version, {}};
    for(auto& chunk : file.chunks)
    {
        entry.chunkIds.push_back(chunk.id);
        for(auto& [node, ids] : tombstonesByNode) ids.erase(chunk.id);
        string id = chunk.id;
        chunks[id] = std::move(chunk);
    }
    files[file.filename] = std::move(entry);
    return replaced;
}

FileMetadata MetadataManager::assemble(const string& name,
                                       const FileEntry& e) const
{
    FileMetadata file{name, e.size, e.checksum, e.timestamp, e.version, {}};
    file.chunks.reserve(e.chunkIds.size());
    for(const auto& id : e.chunkIds) file.chunks.push_back(chunks.at(id));
    return file;
}

optional<FileMetadata> MetadataManager::getMetadata(const string& filename) const
{
    shared_lock lock(mutex);
    auto it = files.find(filename);
    if(it == files.end()) return nullopt;
    return assemble(filename, it->second);
}

int64_t MetadataManager::currentVersion(const string& filename) const
{
    shared_lock lock(mutex);
    auto it = files.find(filename);
    return it == files.end() ? 0 : it->second.version;
}

optional<FileMetadata> MetadataManager::removeFile(const string& filename)
{
    lock_guard writer(writeMutex);
    auto it = files.find(filename);
    if(it == files.end()) return nullopt;
    FileMetadata file = assemble(filename, it->second);

    Transaction tx(db.get(), true);
    retireChunks(db.get(), file.chunks);
    Statement(db.get(), "DELETE FROM files WHERE filename=?").run(filename);
    tx.commit();

    unique_lock lock(mutex);
    totalBytes -= file.size;
    for(const auto& chunk : file.chunks)
    {
        for(const auto& node : chunk.nodes)
        {
            tombstonesByNode[node].insert(chunk.id);
        }
        chunks.erase(chunk.id);
    }
    files.erase(it);
    return file;
}

void MetadataManager::clear()
{
    lock_guard writer(writeMutex);
    Transaction tx(db.get(), true);
    exec(db.get(), "INSERT OR IGNORE INTO tombstones"
                   " SELECT chunk_id, node FROM chunk_nodes;"
                   "DELETE FROM chunk_nodes; DELETE FROM chunks;"
                   "DELETE FROM files;");
    tx.commit();

    unique_lock lock(mutex);
    for(const auto& [id, chunk] : chunks)
    {
        for(const auto& node : chunk.nodes) tombstonesByNode[node].insert(id);
    }
    chunks.clear();
    files.clear();
    totalBytes = 0;
}

optional<ChunkInfo> MetadataManager::getChunk(const string& chunkId) const
{
    shared_lock lock(mutex);
    auto it = chunks.find(chunkId);
    if(it == chunks.end()) return nullopt;
    return it->second;
}

bool MetadataManager::isLive(const string& chunkId) const
{
    shared_lock lock(mutex);
    return chunks.count(chunkId) > 0;
}

vector<ChunkInfo> MetadataManager::allChunks() const
{
    shared_lock lock(mutex);
    vector<ChunkInfo> result;
    result.reserve(chunks.size());
    for(const auto& [id, chunk] : chunks) result.push_back(chunk);
    return result;
}

bool MetadataManager::setChunkNodes(const string& chunkId,
                                    const vector<string>& nodes)
{
    lock_guard writer(writeMutex);
    auto it = chunks.find(chunkId);
    if(it == chunks.end()) return false;

    Transaction tx(db.get(), false);
    Statement(db.get(), "DELETE FROM chunk_nodes WHERE chunk_id=?").run(chunkId);
    {
        Statement insert(db.get(), "INSERT OR IGNORE INTO chunk_nodes VALUES(?,?)");
        for(const auto& node : nodes) insert.run(chunkId, node);
    }
    tx.commit();

    unique_lock lock(mutex);
    it->second.nodes = nodes;
    return true;
}

vector<string> MetadataManager::tombstones(const string& node) const
{
    shared_lock lock(mutex);
    auto it = tombstonesByNode.find(node);
    if(it == tombstonesByNode.end()) return {};
    return {it->second.begin(), it->second.end()};
}

bool MetadataManager::hasTombstone(const string& chunkId,
                                   const string& node) const
{
    shared_lock lock(mutex);
    auto it = tombstonesByNode.find(node);
    return it != tombstonesByNode.end() && it->second.count(chunkId) > 0;
}

void MetadataManager::clearTombstone(const string& chunkId, const string& node)
{
    lock_guard writer(writeMutex);
    auto it = tombstonesByNode.find(node);
    if(it == tombstonesByNode.end() || !it->second.count(chunkId)) return;

    Transaction tx(db.get(), false);
    Statement(db.get(), "DELETE FROM tombstones WHERE chunk_id=? AND node=?")
        .run(chunkId, node);
    tx.commit();

    unique_lock lock(mutex);
    it->second.erase(chunkId);
}

size_t MetadataManager::tombstoneCount() const
{
    shared_lock lock(mutex);
    size_t count = 0;
    for(const auto& [node, ids] : tombstonesByNode) count += ids.size();
    return count;
}

vector<NodeRecord> MetadataManager::loadNodes() const
{
    lock_guard writer(writeMutex);
    vector<NodeRecord> result;
    Statement rows(db.get(), "SELECT name,address,draining FROM nodes ORDER BY name");
    while(rows.next())
    {
        result.push_back({rows.text(0), rows.text(1), rows.integer(2) != 0});
    }
    return result;
}

void MetadataManager::saveNode(const NodeRecord& node)
{
    lock_guard writer(writeMutex);
    Transaction tx(db.get(), true);
    Statement(db.get(), "INSERT OR REPLACE INTO nodes VALUES(?,?,?)")
        .run(node.name, node.address, int64_t{node.draining});
    tx.commit();
}

void MetadataManager::forgetNode(const string& name)
{
    lock_guard writer(writeMutex);
    Transaction tx(db.get(), true);
    Statement(db.get(), "DELETE FROM nodes WHERE name=?").run(name);
    Statement(db.get(), "DELETE FROM tombstones WHERE node=?").run(name);
    tx.commit();

    unique_lock lock(mutex);
    tombstonesByNode.erase(name);
}

MetadataManager::Totals MetadataManager::totals() const
{
    shared_lock lock(mutex);
    return {static_cast<int64_t>(files.size()),
            static_cast<int64_t>(chunks.size()), totalBytes};
}
