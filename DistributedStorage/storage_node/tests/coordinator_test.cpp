#include "test_cluster.h"

#include <thread>

using namespace std;
using Code = BlobError::Code;

#define EXPECT_BLOB_ERROR(statement, expected)                                  \
    try { statement; ADD_FAILURE() << "no error"; }                             \
    catch(const BlobError& e) { EXPECT_EQ(int(e.code), int(expected)) << e.what(); }

TEST_F(CoordinatorTest, RoundTripOfManySizes)
{
    startCluster(3);
    for(size_t size : {0, 1, 7, 8, 9, 16, 1000})
    {
        const string data = text(size);
        put("f" + to_string(size), data);
        EXPECT_EQ(get("f" + to_string(size)), data);
        EXPECT_EQ(c->getFileMetadata("f" + to_string(size)).checksum, ChecksumManager::sha256(data));
    }
    EXPECT_BLOB_ERROR(get("nope"), Code::NotFound);
    EXPECT_BLOB_ERROR(put("../evil", "x"), Code::InvalidArgument);
    EXPECT_BLOB_ERROR(put("big", text((1 << 20) + 1)), Code::TooLarge);
    expectConsistent();
}

TEST_F(CoordinatorTest, UploadIsIdempotent)
{
    startCluster(3);
    put("f", text(50));
    const auto first = c->getFileMetadata("f");
    put("f", text(50));
    const auto second = c->getFileMetadata("f");
    ASSERT_EQ(first.chunks.size(), second.chunks.size());
    for(size_t i = 0; i < first.chunks.size(); ++i) EXPECT_EQ(first.chunks[i].id, second.chunks[i].id);
    EXPECT_EQ(c->metadata().totals().files, 1);
    EXPECT_EQ(c->metadata().totals().bytes, 50);
    expectConsistent();
}

TEST_F(CoordinatorTest, CacheIsInvalidatedByOverwriteAndDelete)
{
    startCluster(3);
    put("f", text(40, 1));
    EXPECT_EQ(get("f"), text(40, 1));
    EXPECT_EQ(c->stats().cacheMisses, 5);
    EXPECT_EQ(get("f"), text(40, 1));
    EXPECT_EQ(c->stats().cacheHits, 5);
    EXPECT_DOUBLE_EQ(c->stats().cacheHitRate(), 0.5);
    EXPECT_EQ(c->chunkCache().bytes(), 40u);

    put("f", text(24, 2));
    EXPECT_EQ(c->chunkCache().bytes(), 0u);
    EXPECT_EQ(get("f"), text(24, 2));

    remove("f");
    EXPECT_EQ(c->chunkCache().bytes(), 0u);
    EXPECT_BLOB_ERROR(get("f"), Code::NotFound);
    expectConsistent();
}

TEST_F(CoordinatorTest, FilesSurviveCoordinatorRestart)
{
    startCluster(3);
    put("a", text(100, 1));
    put("b", text(200, 2));
    put("c", text(10, 3));
    remove("c");
    startCoordinator();
    EXPECT_EQ(get("a"), text(100, 1));
    EXPECT_EQ(get("b"), text(200, 2));
    EXPECT_BLOB_ERROR(get("c"), Code::NotFound);
    EXPECT_EQ(c->stats().nodeRecoveries, 0);
}

TEST_F(CoordinatorTest, ReadsFailOverImmediatelyAndAfterDetection)
{
    config.cacheBytes = 0;
    startCluster(3);
    for(int i = 0; i < 20; ++i) put("f" + to_string(i), text(60, i));

    nodes["Node1"]->kill(); // not detected yet
    for(int i = 0; i < 20; ++i) EXPECT_EQ(get("f" + to_string(i)), text(60, i));
    EXPECT_TRUE(waitDown("Node1"));
    EXPECT_EQ(c->stats().nodeFailures, 1);

    nodes["Node2"]->kill(); // a single replica is enough to read
    for(int i = 0; i < 20; ++i) EXPECT_EQ(get("f" + to_string(i)), text(60, i));
    EXPECT_GT(c->stats().replicaFallbacks, 0);
}

TEST_F(CoordinatorTest, WriteNeedsQuorumAndFailsCleanly)
{
    startCluster(3);
    put("f", text(30, 1));
    nodes["Node1"]->kill();
    put("one-down", text(30, 2));
    nodes["Node2"]->kill();
    EXPECT_BLOB_ERROR(put("f", text(30, 3)), Code::Unavailable);
    EXPECT_EQ(get("f"), text(30, 1)); // the old version is untouched
    nodes["Node1"]->restart();
    nodes["Node2"]->restart();
    c->scrub();
    // The failed upload may have left a replica that is younger than the grace
    // period, so only the live data is compared here.
    EXPECT_TRUE(eventually([&] { return c->getFileMetadata("one-down").chunks[0].nodes.size() == 3; }));
}

TEST_F(CoordinatorTest, ReturningNodeIsHealedAutomatically)
{
    startCluster(3);
    put("deleted", text(80, 1));
    put("overwritten", text(80, 2));
    put("kept", text(80, 3));
    expectConsistent();

    nodes["Node2"]->kill();
    ASSERT_TRUE(waitDown("Node2"));
    remove("deleted");
    put("overwritten", text(80, 4));
    put("new", text(80, 5));
    // Re-creating a deleted file reuses its chunk IDs; the pending deletion
    // must not hit the new data.
    put("flip", text(16, 6));
    remove("flip");
    put("flip", text(16, 6));
    EXPECT_GT(c->metadata().tombstoneCount(), 0u);

    nodes["Node2"]->restart(); // nobody calls RecoverNode
    expectConsistent();
    EXPECT_TRUE(eventually([&] { return c->stats().nodeRecoveries == 1; }));
    EXPECT_GE(c->stats().chunksRecovered, 22);
    EXPECT_BLOB_ERROR(get("deleted"), Code::NotFound);

    // Prove the recovered node can serve everything alone.
    nodes["Node1"]->kill();
    nodes["Node3"]->kill();
    EXPECT_EQ(get("overwritten"), text(80, 4));
    EXPECT_EQ(get("new"), text(80, 5));
    EXPECT_EQ(get("kept"), text(80, 3));
    EXPECT_EQ(get("flip"), text(16, 6));
}

TEST_F(CoordinatorTest, TombstonesSurviveCoordinatorRestart)
{
    startCluster(3);
    put("f", text(80));
    nodes["Node2"]->kill();
    ASSERT_TRUE(waitDown("Node2"));
    remove("f");
    startCoordinator();
    EXPECT_FALSE(nodes["Node2"]->ids().empty());
    nodes["Node2"]->restart();
    expectConsistent();
    EXPECT_TRUE(nodes["Node2"]->ids().empty());
}

TEST_F(CoordinatorTest, FastRestartWithLostDiskIsDetected)
{
    config.heartbeatMaxMisses = 100000; // can never be declared DOWN
    startCluster(3);
    put("f", text(200));
    nodes["Node3"]->kill();
    nodes["Node3"]->wipe();
    nodes["Node3"]->restart();
    expectConsistent();
    EXPECT_EQ(c->stats().nodeFailures, 0);
}

TEST_F(CoordinatorTest, ManualRecoverNode)
{
    startCluster(3);
    put("f", text(80));
    EXPECT_BLOB_ERROR(c->recoverNode("Node9"), Code::NotFound);
    for(const auto& id : nodes["Node1"]->ids()) nodes["Node1"]->disk()->deleteChunk(id);
    const auto report = c->recoverNode("Node1");
    EXPECT_TRUE(report.complete);
    EXPECT_EQ(report.chunksCopied, 10);
    EXPECT_EQ(inconsistency(), "");
    nodes["Node1"]->kill();
    EXPECT_BLOB_ERROR(c->recoverNode("Node1"), Code::Unavailable);
}

TEST_F(CoordinatorTest, CorruptedReplicaIsNeverServedAndIsRepaired)
{
    config.cacheBytes = 0;
    startCluster(3);
    put("f", text(80));
    for(const auto& chunk : c->getFileMetadata("f").chunks) nodes["Node1"]->corrupt(chunk.id);
    for(int i = 0; i < 3; ++i) EXPECT_EQ(get("f"), text(80)); // rotates over replicas
    expectConsistent();
    EXPECT_EQ(c->stats().corruptionsRepaired, 10);
}

TEST_F(CoordinatorTest, AllReplicasCorruptedIsAnErrorNotBadData)
{
    config.cacheBytes = 0;
    startCluster(3);
    put("f", text(8));
    const string id = c->getFileMetadata("f").chunks[0].id;
    for(auto& [name, node] : nodes) node->corrupt(id);
    EXPECT_BLOB_ERROR(get("f"), Code::DataLoss);
}

TEST_F(CoordinatorTest, ScrubberRepairsWithoutReads)
{
    config.scrubInterval = ms(50); // the background thread does the work
    config.orphanGraceSeconds = 0;
    startCluster(3);
    put("f", text(80));
    const auto chunks = c->getFileMetadata("f").chunks;
    nodes["Node1"]->corrupt(chunks[0].id);
    nodes["Node2"]->corrupt(chunks[0].id);
    nodes["Node3"]->disk()->deleteChunk(chunks[1].id);
    const string junk = "abc_0_def";
    nodes["Node1"]->disk()->putChunk(junk, "junk", ChecksumManager::sha256("junk"));
    expectConsistent();
    EXPECT_GE(c->stats().corruptionsRepaired, 2);
    EXPECT_EQ(c->stats().orphansRemoved, 1);
    EXPECT_GE(c->stats().scrubRuns, 1);
}

TEST_F(CoordinatorTest, UnknownChunksGetAGracePeriod)
{
    startCluster(3);
    const string junk = "abc_0_def";
    nodes["Node1"]->disk()->putChunk(junk, "junk", ChecksumManager::sha256("junk"));
    c->scrub();
    EXPECT_EQ(nodes["Node1"]->ids().count(junk), 1u);
}

TEST_F(CoordinatorTest, AddingANodeMovesOnlyAffectedChunks)
{
    config.replicationFactor = 2;
    startCluster(4);
    put("f", text(8 * 1000)); // 1000 chunks
    expectConsistent();
    for(auto& [name, node] : nodes) EXPECT_LT(node->ids().size(), 1000u) << "no spreading";

    map<string, int> putsBefore;
    for(auto& [name, node] : nodes) putsBefore[name] = node->puts;
    addTestNode("Node5");
    c->addNode("Node5", "Node5");
    expectConsistent();
    for(auto& [name, before] : putsBefore) EXPECT_EQ(nodes[name]->puts, before) << name;
    const int moved = nodes["Node5"]->puts;
    printf("  4 -> 5 nodes, RF=2: %d of 2000 replicas moved (%.1f%%), ideal %.1f%%\n",
           moved, moved / 20.0, 100.0 / 5);
    EXPECT_NEAR(moved, 400, 160);
    EXPECT_EQ(c->stats().chunksRebalanced, moved);
    EXPECT_EQ(get("f"), text(8 * 1000));
    EXPECT_BLOB_ERROR(c->addNode("Node5", "Node5"), Code::Conflict);

    startCoordinator(); // membership is persistent
    EXPECT_EQ(c->nodesStatus().size(), 5u);
}

TEST_F(CoordinatorTest, RemovingLiveAndDeadNodesKeepsData)
{
    config.replicationFactor = 2;
    config.cacheBytes = 0;
    startCluster(5);
    put("f", text(8 * 200));
    c->removeNode("Node1");
    EXPECT_TRUE(eventually([&] { return c->nodesStatus().size() == 4; }));
    expectConsistent();
    EXPECT_TRUE(nodes["Node1"]->ids().empty());

    nodes["Node2"]->kill(); // gone for good
    ASSERT_TRUE(waitDown("Node2"));
    c->removeNode("Node2");
    EXPECT_TRUE(eventually([&] { return c->nodesStatus().size() == 3; }));
    nodes.at("Node2")->wipe();
    expectConsistent();
    EXPECT_EQ(get("f"), text(8 * 200));

    c->removeNode("Node3");
    EXPECT_BLOB_ERROR(c->removeNode("Node4"), Code::Conflict); // quorum is 2
}

TEST_F(CoordinatorTest, StandInNodeTakesWritesAndHandsThemBack)
{
    startCluster(4); // RF 3
    nodes["Node1"]->kill();
    ASSERT_TRUE(waitDown("Node1"));
    put("f", text(8 * 50));
    for(const auto& chunk : c->getFileMetadata("f").chunks) EXPECT_EQ(chunk.nodes.size(), 3u);
    nodes["Node1"]->restart();
    expectConsistent();
}

TEST_F(CoordinatorTest, DownloadIsASnapshot)
{
    config.cacheBytes = 0;
    startCluster(3);
    put("f", text(80, 1));
    {
        auto reader = c->openDownload("f");
        string data = *reader->readChunk(0);
        put("f", text(80, 2));
        remove("f");
        for(size_t i = 1; i < 10; ++i) data += *reader->readChunk(i);
        EXPECT_EQ(data, text(80, 1));
    }
    expectConsistent(); // the old chunks are collected once the reader is gone
}

TEST_F(CoordinatorTest, AbandonedUploadLeavesNothing)
{
    startCluster(3);
    {
        auto upload = c->beginUpload("f");
        upload->append(text(50));
        EXPECT_FALSE(nodes["Node1"]->ids().empty());
    }
    {
        auto upload = c->beginUpload("f");
        upload->append(text(50));
        EXPECT_BLOB_ERROR(upload->commit(string(64, '0')), Code::InvalidArgument);
    }
    EXPECT_BLOB_ERROR(get("f"), Code::NotFound);
    expectConsistent();
}

TEST_F(CoordinatorTest, ResetDeletesEverything)
{
    startCluster(3);
    put("a", text(80));
    nodes["Node2"]->kill();
    ASSERT_TRUE(waitDown("Node2"));
    c->resetCluster();
    EXPECT_EQ(c->metadata().totals().files, 0);
    EXPECT_EQ(state("Node2"), HeartbeatManager::State::Down);
    EXPECT_EQ(state("Node1"), HeartbeatManager::State::Up);
    nodes["Node2"]->restart();
    expectConsistent();
}

// Clients overwrite, read and delete the same few files while nodes crash, lose
// disks and join, and while the scrubber runs. Every successful read must
// return one complete version, and the cluster must converge afterwards.
TEST_F(CoordinatorTest, ConcurrentClientsWithFailures)
{
    config.scrubInterval = ms(40);
    config.orphanGraceSeconds = 0;
    config.cacheBytes = 400; // force evictions
    startCluster(4);

    const auto deadline = chrono::steady_clock::now() + chrono::seconds(4);
    auto running = [&] { return chrono::steady_clock::now() < deadline; };
    atomic<int> reads{0}, writes{0}, torn{0}, lost{0};

    vector<thread> clients;
    for(int t = 0; t < 8; ++t)
    {
        clients.emplace_back([&, t] {
            for(int i = 0; running(); ++i)
            {
                const string name = "f" + to_string((i + t) % 4);
                try
                {
                    switch((i * 5 + t) % 8)
                    {
                    case 0: remove(name); break;
                    case 1: case 2: case 3: put(name, text(20 + (i % 7) * 11, i % 7)); ++writes; break;
                    default:
                        auto download = c->openDownload(name);
                        string data;
                        for(size_t k = 0; k < download->metadata().chunks.size(); ++k)
                            data += *download->readChunk(k);
                        if(ChecksumManager::sha256(data) != download->metadata().checksum) ++torn;
                        ++reads;
                    }
                }
                catch(const BlobError& e)
                {
                    if(e.code == Code::DataLoss) ++lost;
                }
            }
        });
    }
    thread chaos([&] {
        addTestNode("Node5");
        c->addNode("Node5", "Node5");
        for(int i = 0; running(); ++i)
        {
            auto& node = nodes["Node" + to_string(1 + i % 5)];
            node->kill();
            this_thread::sleep_for(ms(60)); // long enough to be declared DOWN
            if(i % 3 == 0) node->wipe();
            node->restart();
            // Let it heal: losing a second disk before that is real data loss
            // for chunks with only a quorum of replicas.
            eventually([&] { return c->recoverNode(node->name).complete; });
        }
    });
    for(auto& t : clients) t.join();
    chaos.join();
    printf("  %d reads, %d writes, %d failures injected\n", reads.load(), writes.load(),
           int(c->stats().nodeFailures));
    EXPECT_EQ(torn, 0);
    EXPECT_EQ(lost, 0);
    EXPECT_GT(reads, 50);
    EXPECT_GT(writes, 50);

    expectConsistent();
    for(int i = 0; i < 4; ++i)
    {
        const string name = "f" + to_string(i);
        if(auto file = c->metadata().getMetadata(name))
        {
            EXPECT_EQ(ChecksumManager::sha256(get(name)), file->checksum);
        }
    }
}
