#include "MetadataManager.h"

#include <gtest/gtest.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <thread>

using namespace std;
namespace fs = std::filesystem;

namespace
{
struct TempDir
{
    string path;
    TempDir()
    {
        string pattern = (fs::temp_directory_path() / "metaXXXXXX").string();
        path = mkdtemp(pattern.data());
    }
    ~TempDir() { fs::remove_all(path); }
};

FileMetadata file(const string& name, const vector<string>& ids,
                  const vector<string>& nodes = {"Node1", "Node2"})
{
    FileMetadata f;
    f.filename = name;
    f.checksum = "sum-of-" + name;
    f.timestamp = "2026-01-01 00:00:00";
    for(auto& id : ids)
    {
        f.chunks.push_back({id, 10, "sha-" + id, nodes});
        f.size += 10;
    }
    return f;
}
}

TEST(MetadataManager, SurvivesReopen)
{
    TempDir dir;
    string path = dir.path + "/m.db";
    // More than ten chunks: order must be numeric, not lexicographic.
    vector<string> ids;
    for(int i = 0; i < 12; ++i) ids.push_back("c" + to_string(i));
    {
        MetadataManager m(path);
        m.commitFile(file("a.txt", ids));
        m.commitFile(file("empty", {}));
        m.commitFile(file("gone", {"g0"}));
        m.removeFile("gone");
        m.setChunkNodes("c1", {"Node3"});
        m.saveNode({"Node1", "host:1", false});
        m.saveNode({"Node2", "host:2", true});
    }
    MetadataManager m(path);
    auto a = m.getMetadata("a.txt");
    ASSERT_TRUE(a);
    EXPECT_EQ(a->size, 120);
    EXPECT_EQ(a->checksum, "sum-of-a.txt");
    ASSERT_EQ(a->chunks.size(), 12u);
    for(int i = 0; i < 12; ++i) EXPECT_EQ(a->chunks[i].id, ids[i]);
    EXPECT_EQ(a->chunks[0].sha256, "sha-c0");
    EXPECT_EQ(a->chunks[1].nodes, vector<string>{"Node3"});
    EXPECT_TRUE(m.getMetadata("empty"));
    EXPECT_FALSE(m.getMetadata("gone"));
    EXPECT_TRUE(m.hasTombstone("g0", "Node1"));
    EXPECT_EQ(m.totals().files, 2);
    EXPECT_EQ(m.totals().bytes, 120);
    ASSERT_EQ(m.loadNodes().size(), 2u);
    EXPECT_TRUE(m.loadNodes()[1].draining);
}

TEST(MetadataManager, OverwriteTombstonesOnlyReplacedChunks)
{
    MetadataManager m(":memory:");
    m.commitFile(file("f", {"keep", "old"}, {"Node1"}));
    auto replaced = m.commitFile(file("f", {"keep", "new"}, {"Node2"}));
    ASSERT_EQ(replaced.size(), 1u);
    EXPECT_EQ(replaced[0].id, "old");
    EXPECT_TRUE(m.hasTombstone("old", "Node1"));
    EXPECT_FALSE(m.isLive("old"));
    EXPECT_EQ(m.getChunk("keep")->nodes.size(), 2u); // replicas merged
    EXPECT_EQ(m.totals().files, 1);
    EXPECT_EQ(m.totals().chunks, 2);
    EXPECT_EQ(m.totals().bytes, 20);
}

TEST(MetadataManager, ReuploadRevivesTombstonedChunk)
{
    MetadataManager m(":memory:");
    m.commitFile(file("f", {"c"}));
    m.removeFile("f");
    EXPECT_EQ(m.tombstoneCount(), 2u);
    m.commitFile(file("f", {"c"}));
    EXPECT_EQ(m.tombstoneCount(), 0u);
    EXPECT_TRUE(m.isLive("c"));

    m.removeFile("f");
    m.clearTombstone("c", "Node1");
    EXPECT_TRUE(m.tombstones("Node1").empty());
    EXPECT_EQ(m.tombstones("Node2"), vector<string>{"c"});
    EXPECT_FALSE(m.setChunkNodes("c", {"Node1"}));
}

TEST(MetadataManager, CrashDuringUseLosesNothingCommitted)
{
    TempDir dir;
    MetadataManager live(dir.path + "/m.db");
    live.commitFile(file("a", {"c0"}));
    // Copy database + WAL while it is open: the state a killed process leaves.
    string copy = dir.path + "/copy.db";
    fs::copy(dir.path + "/m.db", copy);
    fs::copy(dir.path + "/m.db-wal", copy + "-wal");
    MetadataManager recovered(copy);
    EXPECT_TRUE(recovered.getMetadata("a"));
}

TEST(MetadataManager, ConcurrentReadersAndWriters)
{
    TempDir dir;
    MetadataManager m(dir.path + "/m.db");
    atomic<bool> stop{false};
    vector<thread> readers, writers;
    for(int t = 0; t < 4; ++t)
    {
        readers.emplace_back([&] {
            while(!stop)
            {
                // A snapshot is always internally consistent.
                if(auto f = m.getMetadata("shared"))
                {
                    ASSERT_EQ(f->size, int64_t(f->chunks.size()) * 10);
                }
                m.allChunks();
                m.totals();
            }
        });
    }
    for(int t = 0; t < 4; ++t)
    {
        writers.emplace_back([&, t] {
            for(int i = 0; i < 30; ++i)
            {
                vector<string> ids;
                for(int c = 0; c <= (i + t) % 5; ++c)
                {
                    ids.push_back("s" + to_string(t) + "_" + to_string(c));
                }
                m.commitFile(file("shared", ids));
                string own = "own" + to_string(t);
                m.commitFile(file(own, {own}));
                m.setChunkNodes(own, {"Node3"});
                if(i % 2) m.removeFile(own);
                m.clearTombstone(own, "Node3");
            }
        });
    }
    for(auto& t : writers) t.join();
    stop = true;
    for(auto& t : readers) t.join();
    EXPECT_EQ(m.totals().files, 1);
}
