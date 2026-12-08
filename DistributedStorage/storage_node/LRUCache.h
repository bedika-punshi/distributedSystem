#ifndef LRU_CACHE_H
#define LRU_CACHE_H

#include <cstddef>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>

// Thread-safe LRU cache bounded by the total bytes of its values.
//
// A plain mutex is used on purpose: every get() reorders the recency list, so
// there are no read-only operations a shared_mutex could run in parallel.
// Values are shared_ptrs, which keeps large copies outside the lock and lets a
// reader keep using a value that is evicted or invalidated meanwhile.
class LRUCache
{
public:
    using Value = std::shared_ptr<const std::string>;

    explicit LRUCache(size_t capacityBytes);

    Value get(const std::string& key); // nullptr on a miss
    void put(const std::string& key, Value value);
    void erase(const std::string& key);
    void clear();

    size_t bytes() const;
    size_t entries() const;
    size_t capacity() const { return capacityBytes; }

private:
    using Entry = std::pair<std::string, Value>;

    const size_t capacityBytes;
    mutable std::mutex mutex;
    size_t usedBytes = 0;
    std::list<Entry> order; // most recently used first
    std::unordered_map<std::string, std::list<Entry>::iterator> index;

    void eraseLocked(const std::string& key);
};

#endif
