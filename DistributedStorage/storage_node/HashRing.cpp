#include "HashRing.h"

#include "Murmur3.h"

#include <algorithm>
#include <mutex>
#include <stdexcept>

using namespace std;

HashRing::HashRing(int virtualNodes) : virtualNodes(virtualNodes)
{
    if(virtualNodes < 1)
    {
        throw invalid_argument("virtual node count must be at least 1");
    }
}

void HashRing::addNode(const string& node)
{
    unique_lock lock(mutex);
    if(!members.insert(node).second)
    {
        return;
    }
    for(int i = 0; i < virtualNodes; ++i)
    {
        // On a 64-bit collision the first owner keeps the point.
        ring.emplace(stableHash(node + "#" + to_string(i)), node);
    }
}

void HashRing::removeNode(const string& node)
{
    unique_lock lock(mutex);
    if(members.erase(node) == 0)
    {
        return;
    }
    for(auto it = ring.begin(); it != ring.end();)
    {
        it = it->second == node ? ring.erase(it) : next(it);
    }
}

bool HashRing::hasNode(const string& node) const
{
    shared_lock lock(mutex);
    return members.count(node) > 0;
}

string HashRing::getNode(const string& key) const
{
    auto owners = getNodes(key, 1);
    return owners.empty() ? string() : owners.front();
}

vector<string> HashRing::getNodes(const string& key, size_t count) const
{
    shared_lock lock(mutex);
    return walk(key, count);
}

vector<string> HashRing::getPreferenceList(const string& key) const
{
    shared_lock lock(mutex);
    return walk(key, members.size());
}

vector<string> HashRing::nodes() const
{
    shared_lock lock(mutex);
    return {members.begin(), members.end()};
}

size_t HashRing::size() const
{
    shared_lock lock(mutex);
    return members.size();
}

vector<string> HashRing::walk(const string& key, size_t count) const
{
    vector<string> result;
    count = min(count, members.size());

    auto it = ring.lower_bound(stableHash(key));
    for(size_t step = 0; step < ring.size() && result.size() < count; ++step)
    {
        if(it == ring.end())
        {
            it = ring.begin();
        }
        if(find(result.begin(), result.end(), it->second) == result.end())
        {
            result.push_back(it->second);
        }
        ++it;
    }
    return result;
}
