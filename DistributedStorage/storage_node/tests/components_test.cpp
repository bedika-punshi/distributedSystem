#include "ChecksumManager.h"
#include "FilenameValidator.h"
#include "LRUCache.h"
#include "StatsManager.h"

#include <gtest/gtest.h>

#include <thread>
#include <vector>

using namespace std;

static LRUCache::Value val(size_t size, char c = 'x')
{
    return make_shared<const string>(size, c);
}

TEST(LRUCache, EvictsLeastRecentlyUsedByBytes)
{
    LRUCache cache(100);
    cache.put("a", val(40));
    cache.put("b", val(40));
    ASSERT_TRUE(cache.get("a")); // "b" is now the oldest
    cache.put("c", val(40));
    EXPECT_TRUE(cache.get("a"));
    EXPECT_FALSE(cache.get("b"));
    EXPECT_TRUE(cache.get("c"));
    EXPECT_EQ(cache.bytes(), 80u);

    cache.put("d", val(100)); // needs the whole budget
    EXPECT_EQ(cache.entries(), 1u);
    EXPECT_EQ(cache.bytes(), 100u);
}

TEST(LRUCache, ReplaceEraseAndOversized)
{
    LRUCache cache(100);
    cache.put("a", val(60, '1'));
    cache.put("a", val(30, '2'));
    EXPECT_EQ(cache.bytes(), 30u);
    EXPECT_EQ(cache.get("a")->front(), '2');

    auto held = cache.get("a");
    cache.erase("a");
    EXPECT_FALSE(cache.get("a"));
    EXPECT_EQ(cache.bytes(), 0u);
    EXPECT_EQ(held->size(), 30u); // a reader keeps its value

    cache.put("big", val(101));
    EXPECT_FALSE(cache.get("big"));
    EXPECT_EQ(cache.entries(), 0u);
}

TEST(LRUCache, ConcurrentAccessKeepsTheBound)
{
    LRUCache cache(5000);
    vector<thread> threads;
    for(int t = 0; t < 8; ++t)
    {
        threads.emplace_back([&, t] {
            for(int i = 0; i < 3000; ++i)
            {
                string key = to_string((i * 7 + t) % 100);
                if(i % 3 == 0) cache.put(key, val(100));
                else if(i % 31 == 0) cache.erase(key);
                else if(auto v = cache.get(key)) ASSERT_EQ(v->size(), 100u);
                ASSERT_LE(cache.bytes(), 5000u);
            }
        });
    }
    for(auto& t : threads) t.join();
    EXPECT_EQ(cache.bytes(), cache.entries() * 100);
}

TEST(StatsManager, ConcurrentCountersAndHitRate)
{
    StatsManager stats;
    EXPECT_EQ(stats.cacheHitRate(), 0.0);
    vector<thread> threads;
    for(int t = 0; t < 8; ++t)
    {
        threads.emplace_back([&] {
            for(int i = 0; i < 1000; ++i)
            {
                stats.cacheHits += 3;
                stats.cacheMisses++;
            }
        });
    }
    for(auto& t : threads) t.join();
    EXPECT_EQ(stats.cacheHits, 24000);
    EXPECT_DOUBLE_EQ(stats.cacheHitRate(), 0.75);
    stats.reset();
    EXPECT_EQ(stats.cacheMisses, 0);
}

TEST(ChecksumManager, KnownVectorsAndStreaming)
{
    EXPECT_EQ(ChecksumManager::sha256(""),
              "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    EXPECT_EQ(ChecksumManager::sha256("abc"),
              "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

    string data(1000, 'q');
    ChecksumManager::Stream stream;
    stream.update(string_view(data).substr(0, 13));
    stream.update(string_view(data).substr(13));
    EXPECT_EQ(stream.finish(), ChecksumManager::sha256(data));

    string sum = ChecksumManager::sha256(data);
    EXPECT_TRUE(ChecksumManager::verify(data, sum));
    data[500] ^= 1; // a single flipped bit
    EXPECT_FALSE(ChecksumManager::verify(data, sum));
}

TEST(FilenameValidator, RejectsDangerousNames)
{
    for(const string& bad : vector<string>{
            "", ".", "..", "../etc/passwd", "a/b", "/etc/passwd", "a\\b",
            "C:\\x", "a..b", string("a\0b", 3), "line\nbreak", "\x7f",
            string(256, 'a')})
    {
        EXPECT_NE(filenameError(bad), "") << bad;
    }
    for(const string& good : vector<string>{
            "a.txt", "report (final).pdf", ".hidden", "नमस्ते.txt",
            string(255, 'a')})
    {
        EXPECT_EQ(filenameError(good), "") << good;
    }
}

TEST(FilenameValidator, ChunkIdsAreSafeAndDeterministic)
{
    string fileId = fileIdFor("नमस्ते.txt");
    string sum = ChecksumManager::sha256("data");
    string id = makeChunkId(fileId, 7, sum);
    EXPECT_TRUE(isValidChunkId(id));
    EXPECT_EQ(id, makeChunkId(fileIdFor("नमस्ते.txt"), 7, sum));
    EXPECT_NE(id, makeChunkId(fileId, 8, sum));
    EXPECT_NE(id, makeChunkId(fileIdFor("other"), 7, sum));
    EXPECT_NE(id, makeChunkId(fileId, 7, ChecksumManager::sha256("data2")));

    EXPECT_FALSE(isValidChunkId("../x"));
    EXPECT_FALSE(isValidChunkId("ab/cd"));
    EXPECT_FALSE(isValidChunkId(""));
}
