#ifndef HASH_RING_H
#define HASH_RING_H

#include <map>
#include <string>
#include <vector>

using namespace std;

class HashRing
{
private:

    map<size_t,string> ring;

public:

    void addNode(string node);

    string getNode(string filename);

    vector<string> getNodes(string filename,
                             int count);
};

#endif