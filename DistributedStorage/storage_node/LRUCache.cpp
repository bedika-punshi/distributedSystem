#include "LRUCache.h"

using namespace std;

LRUCache::LRUCache(size_t capacityBytes) : capacityBytes(capacityBytes) {}

LRUCache::Value LRUCache::get(const string& key)
{
    lock_guard lock(mutex);
    auto it = index.find(key);
    if(it == index.end())
    {
        return nullptr;
    }
    order.splice(order.begin(), order, it->second);
    return it->second->second;
}

void LRUCache::put(const string& key, Value value)
{
    lock_guard lock(mutex);
    eraseLocked(key);
    if(!value || value->size() > capacityBytes)
    {
        return;
    }
    usedBytes += value->size();
    order.emplace_front(key, std::move(value));
    index[key] = order.begin();

    while(usedBytes > capacityBytes)
    {
        // Copy: eraseLocked destroys the list node that holds the key.
        const string victim = order.back().first;
        eraseLocked(victim);
    }
}

void LRUCache::erase(const string& key)
{
    lock_guard lock(mutex);
    eraseLocked(key);
}

void LRUCache::clear()
{
    lock_guard lock(mutex);
    index.clear();
    order.clear();
    usedBytes = 0;
}

size_t LRUCache::bytes() const
{
    lock_guard lock(mutex);
    return usedBytes;
}

size_t LRUCache::entries() const
{
    lock_guard lock(mutex);
    return order.size();
}

void LRUCache::eraseLocked(const string& key)
{
    auto it = index.find(key);
    if(it == index.end())
    {
        return;
    }
    usedBytes -= it->second->second->size();
    order.erase(it->second);
    index.erase(it);
}
