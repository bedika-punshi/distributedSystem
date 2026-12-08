#include "LRUCache.h"

using namespace std;

LRUCache::LRUCache(int size)
{
    capacity = size;
}

bool LRUCache::get(string key,
                   string &value)
{
    if(cacheMap.find(key) == cacheMap.end())
    {
        return false;
    }

    auto it = cacheMap[key];

    value = it->second;

    cacheList.splice(cacheList.begin(),
                     cacheList,
                     it);

    return true;
}

void LRUCache::put(string key,
                   string value)
{
    if(cacheMap.find(key) != cacheMap.end())
    {
        cacheList.erase(cacheMap[key]);
    }

    cacheList.push_front({key,value});

    cacheMap[key] = cacheList.begin();

    if(cacheList.size() > capacity)
    {
        auto last = cacheList.back();

        cacheMap.erase(last.first);

        cacheList.pop_back();
    }
}

void LRUCache::clear()
{
    cacheList.clear();
    cacheMap.clear();
}