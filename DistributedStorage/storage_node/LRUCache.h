#ifndef LRU_CACHE_H
#define LRU_CACHE_H

#include <unordered_map>
#include <list>
#include <string>

using namespace std;

class LRUCache
{
private:

    int capacity;

    list<pair<string,string>> cacheList;

    unordered_map<string,
                  list<pair<string,string>>::iterator> cacheMap;

public:

    LRUCache(int size);

    bool get(string key,
             string &value);

    void put(string key,
             string value);

    void clear();
};

#endif