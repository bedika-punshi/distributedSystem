#include "HashRing.h"
#include "Murmur3.h"

#include <gtest/gtest.h>

#include <cstdio>
#include <map>
#include <set>

using namespace std;

namespace
{
const int kKeys = 100000;

string key(int i) { return "chunk-" + to_string(i); }

void fill(HashRing& ring, int nodes)
{
    for(int i = 1; i <= nodes; ++i)
    {
        ring.addNode("Node" + to_string(i));
    }
}
}

TEST(Murmur3, MatchesReferenceVectors)
{
    EXPECT_EQ(murmur3_128("", 0), make_pair(uint64_t{0}, uint64_t{0}));
    EXPECT_EQ(murmur3_128("hello", 5),
              make_pair(uint64_t{0xcbd8a7b341bd9b02ULL},
                        uint64_t{0x5b1e906a48ae1d19ULL}));
    string fox = "The quick brown fox jumps over the lazy dog";
    EXPECT_EQ(murmur3_128(fox.data(), fox.size()),
              make_pair(uint64_t{0xe34bbc7bbc071b6cULL},
                        uint64_t{0x7a433ca9c49a9347ULL}));
}

TEST(HashRing, EmptyRingAndDistinctReplicas)
{
    HashRing ring;
    EXPECT_EQ(ring.getNode("x"), "");
    EXPECT_TRUE(ring.getNodes("x", 3).empty());

    fill(ring, 5);
    for(int i = 0; i < 1000; ++i)
    {
        auto nodes = ring.getNodes(key(i), 3);
        EXPECT_EQ(nodes.size(), 3u);
        EXPECT_EQ(set<string>(nodes.begin(), nodes.end()).size(), 3u);
        EXPECT_EQ(nodes.front(), ring.getNode(key(i)));
    }
    EXPECT_EQ(ring.getNodes("x", 99).size(), 5u);
}

TEST(HashRing, PlacementDoesNotDependOnInsertionOrder)
{
    HashRing a, b;
    a.addNode("Node1"); a.addNode("Node2"); a.addNode("Node3");
    b.addNode("Node3"); b.addNode("Node1"); b.addNode("Node2");
    for(int i = 0; i < 1000; ++i)
    {
        EXPECT_EQ(a.getNodes(key(i), 2), b.getNodes(key(i), 2));
    }
}

TEST(HashRing, VirtualNodesBalanceLoad)
{
    const int n = 5;
    const int replicas = 3;
    HashRing ring(128);
    fill(ring, n);

    map<string, int> primary, total;
    for(int i = 0; i < kKeys; ++i)
    {
        auto nodes = ring.getNodes(key(i), replicas);
        primary[nodes[0]]++;
        for(auto& node : nodes)
        {
            total[node]++;
        }
    }

    const double meanPrimary = double(kKeys) / n;
    const double meanTotal = double(kKeys) * replicas / n;
    printf("  %d keys, %d nodes, 128 vnodes, RF=%d\n", kKeys, n, replicas);
    for(auto& [node, count] : total)
    {
        printf("  %s primary=%6d (%+.1f%%)  replicas=%6d (%+.1f%%)\n",
               node.c_str(), primary[node],
               100 * (primary[node] / meanPrimary - 1), count,
               100 * (count / meanTotal - 1));
        EXPECT_NEAR(primary[node], meanPrimary, meanPrimary * 0.30);
        EXPECT_NEAR(count, meanTotal, meanTotal * 0.20);
        // Placement really spreads: no node holds every chunk.
        EXPECT_LT(count, kKeys);
    }
    EXPECT_EQ(total.size(), size_t(n));
}

TEST(HashRing, AddingNodeMovesAboutOneNthOfKeys)
{
    HashRing ring(128);
    fill(ring, 5);
    vector<string> before;
    for(int i = 0; i < kKeys; ++i)
    {
        before.push_back(ring.getNode(key(i)));
    }

    ring.addNode("Node6");
    int moved = 0;
    for(int i = 0; i < kKeys; ++i)
    {
        string now = ring.getNode(key(i));
        if(now != before[i])
        {
            ++moved;
            // Keys only ever move *to* the new node, never between old ones.
            ASSERT_EQ(now, "Node6");
        }
    }
    const double expected = kKeys / 6.0;
    printf("  5 -> 6 nodes: moved %d of %d keys (%.1f%%), ideal K/N = %.1f%%\n",
           moved, kKeys, 100.0 * moved / kKeys, 100.0 / 6);
    EXPECT_NEAR(moved, expected, expected * 0.30);
}

TEST(HashRing, RemovingNodeRestoresPreviousPlacement)
{
    HashRing ring(128), reference(128);
    fill(ring, 4);
    fill(reference, 4);
    ring.addNode("Node9");
    ring.removeNode("Node9");
    EXPECT_FALSE(ring.hasNode("Node9"));
    for(int i = 0; i < 1000; ++i)
    {
        EXPECT_EQ(ring.getNodes(key(i), 3), reference.getNodes(key(i), 3));
    }
}
