#ifndef HASH_RING_H
#define HASH_RING_H

#include <cstdint>
#include <map>
#include <set>
#include <shared_mutex>
#include <string>
#include <vector>

// Consistent hash ring with virtual nodes. Thread-safe.
class HashRing
{
public:
    explicit HashRing(int virtualNodes = 128);

    void addNode(const std::string& node);
    void removeNode(const std::string& node);
    bool hasNode(const std::string& node) const;

    // Owner of the key; empty string if the ring is empty.
    std::string getNode(const std::string& key) const;

    // Up to `count` *distinct* physical nodes, in preference order, found by
    // walking clockwise from the key. The first element is getNode(key).
    std::vector<std::string> getNodes(const std::string& key,
                                      size_t count) const;

    // All nodes in preference order for the key.
    std::vector<std::string> getPreferenceList(const std::string& key) const;

    std::vector<std::string> nodes() const;
    size_t size() const;

private:
    const int virtualNodes;
    mutable std::shared_mutex mutex;
    std::map<uint64_t, std::string> ring;
    std::set<std::string> members;

    std::vector<std::string> walk(const std::string& key, size_t count) const;
};

#endif
