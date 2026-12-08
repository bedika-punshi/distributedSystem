#ifndef TEST_CLUSTER_H
#define TEST_CLUSTER_H

#include "Coordinator.h"
#include "StorageNode.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <functional>

namespace fs = std::filesystem;

struct TempDir
{
    std::string path;
    TempDir()
    {
        std::string pattern = (fs::temp_directory_path() / "blobXXXXXX").string();
        path = mkdtemp(pattern.data());
    }
    ~TempDir() { fs::remove_all(path); }
};

// A node process in miniature: the real on-disk store behind a fake network.
class TestNode final : public NodeClient
{
public:
    TestNode(std::string name, std::string dir) : name(name), dir(dir) { restart(); }

    const std::string name, dir;
    std::atomic<bool> up{true};
    std::atomic<int> puts{0};

    void kill() { up = false; }
    void restart()
    {
        auto fresh = std::make_shared<StorageNode>(name, dir);
        std::lock_guard lock(mutex);
        store = fresh;
        up = true;
    }
    void wipe() { fs::remove_all(dir); }
    std::shared_ptr<StorageNode> disk() const
    {
        std::lock_guard lock(mutex);
        return store;
    }
    std::set<std::string> ids() const
    {
        std::set<std::string> result;
        disk()->listChunks([&](const std::string& id, int64_t, int64_t) { result.insert(id); });
        return result;
    }
    // Flips one byte on disk behind the node's back.
    void corrupt(const std::string& id)
    {
        for(const auto& entry : fs::recursive_directory_iterator(dir + "/chunks"))
        {
            if(entry.path().filename() != id) continue;
            std::fstream file(entry.path(), std::ios::in | std::ios::out | std::ios::binary);
            char c = static_cast<char>(file.get() ^ 0x55);
            file.seekp(0);
            file.put(c);
            return;
        }
        FAIL() << "no chunk " << id << " on " << name;
    }

    bool ping(std::string& instance) override
    {
        if(!up) return false;
        instance = disk()->getInstanceId();
        return true;
    }
    Result putChunk(const std::string& id, const std::string& data,
                    const std::string& sha) override
    {
        if(!up) return Result::Unavailable;
        ++puts;
        return convert(disk()->putChunk(id, data, sha));
    }
    Result getChunk(const std::string& id, std::string& data) override
    {
        return up ? convert(disk()->getChunk(id, data)) : Result::Unavailable;
    }
    Result deleteChunk(const std::string& id) override
    {
        return up ? convert(disk()->deleteChunk(id)) : Result::Unavailable;
    }
    Result checksumChunk(const std::string& id, std::string& sha) override
    {
        int64_t size;
        return up ? convert(disk()->checksumChunk(id, sha, size)) : Result::Unavailable;
    }
    Result listChunks(std::vector<Entry>& chunks) override
    {
        if(!up) return Result::Unavailable;
        chunks.clear();
        disk()->listChunks([&](const std::string& id, int64_t size, int64_t age) {
            chunks.push_back({id, size, age});
        });
        return Result::Ok;
    }

private:
    mutable std::mutex mutex;
    std::shared_ptr<StorageNode> store;

    static Result convert(StorageNode::Result r)
    {
        if(r == StorageNode::Result::Ok) return Result::Ok;
        return r == StorageNode::Result::NotFound ? Result::NotFound : Result::Error;
    }
};

inline bool eventually(const std::function<bool()>& condition)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while(std::chrono::steady_clock::now() < deadline)
    {
        if(condition()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return condition();
}

struct CoordinatorTest : testing::Test
{
    using ms = std::chrono::milliseconds;

    TempDir dir;
    CoordinatorConfig config;
    std::map<std::string, std::shared_ptr<TestNode>> nodes; // "address" == name
    std::unique_ptr<Coordinator> c;

    CoordinatorTest()
    {
        config.metadataPath = dir.path + "/metadata.db";
        config.chunkSize = 8;
        config.maxFileSize = 1 << 20;
        config.heartbeatInterval = ms(10);
        config.maintenanceInterval = ms(50);
        config.retryBackoff = ms(1);
        config.scrubInterval = ms(0);
        config.orphanGraceSeconds = 3600;
    }

    void addTestNode(const std::string& name)
    {
        nodes[name] = std::make_shared<TestNode>(name, dir.path + "/" + name);
    }
    void startCluster(int count)
    {
        for(int i = 1; i <= count; ++i)
        {
            const std::string name = "Node" + std::to_string(i);
            addTestNode(name);
            config.nodes.emplace_back(name, name);
        }
        startCoordinator();
    }
    void startCoordinator()
    {
        c.reset();
        c = std::make_unique<Coordinator>(
            config, [this](const std::string&, const std::string& a) { return nodes.at(a); });
        c->start();
    }

    void put(const std::string& name, const std::string& data)
    {
        auto upload = c->beginUpload(name);
        upload->append(data);
        upload->commit();
    }
    std::string get(const std::string& name)
    {
        auto download = c->openDownload(name);
        std::string data;
        for(size_t i = 0; i < download->metadata().chunks.size(); ++i)
        {
            data += *download->readChunk(i);
        }
        return data;
    }
    void remove(const std::string& name) { c->deleteFile(name); }

    static std::string text(size_t size, int seed = 0)
    {
        std::string s(size, 0);
        uint32_t x = 12345u + static_cast<uint32_t>(seed) * 7919u;
        for(char& ch : s) ch = static_cast<char>((x = x * 1103515245u + 12345u) >> 16);
        return s;
    }

    HeartbeatManager::State state(const std::string& node)
    {
        for(auto& n : c->nodesStatus()) if(n.record.name == node) return n.heartbeat.state;
        return HeartbeatManager::State::Down;
    }
    bool waitDown(const std::string& node)
    {
        return eventually([&] { return state(node) == HeartbeatManager::State::Down; });
    }

    // Looks at the disks directly: every chunk is intact on exactly the nodes
    // the ring assigns, the metadata says so too, and nothing else is stored.
    std::string inconsistency()
    {
        HashRing ring(config.virtualNodes);
        for(auto& n : c->nodesStatus()) if(!n.record.draining) ring.addNode(n.record.name);
        std::map<std::string, std::set<std::string>> expected;
        for(const auto& chunk : c->metadata().allChunks())
        {
            auto owners = ring.getNodes(chunk.id, config.replicationFactor);
            if(std::set<std::string>(owners.begin(), owners.end()) !=
               std::set<std::string>(chunk.nodes.begin(), chunk.nodes.end()))
            {
                return "metadata lists other nodes for " + chunk.id;
            }
            for(const auto& owner : owners)
            {
                std::string sum;
                int64_t size = 0;
                if(nodes.at(owner)->disk()->checksumChunk(chunk.id, sum, size) !=
                       StorageNode::Result::Ok || sum != chunk.sha256)
                {
                    return "bad or missing replica of " + chunk.id + " on " + owner;
                }
                expected[owner].insert(chunk.id);
            }
        }
        for(auto& [name, node] : nodes)
        {
            if(fs::exists(node->dir) && node->ids() != expected[name])
            {
                return "unexpected chunks on " + name;
            }
        }
        if(c->metadata().tombstoneCount() != 0) return "tombstones left";
        return "";
    }
    void expectConsistent()
    {
        EXPECT_TRUE(eventually([&] { return inconsistency().empty(); })) << inconsistency();
    }
};

#endif
