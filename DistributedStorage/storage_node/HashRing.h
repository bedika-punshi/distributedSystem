#ifndef HASH_RING_H
#define HASH_RING_H

#include <map>
#include <string>

using namespace std;

class HashRing
{
private:

    map<size_t,string> ring;

public:

    void addNode(string node);

    string getNode(string filename);
};

#endif