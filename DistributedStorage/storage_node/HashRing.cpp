#include "HashRing.h"

#include <functional>
#include <iostream>

using namespace std;

void HashRing::addNode(string node)
{
    size_t hashValue =
        hash<string>{}(node);

    ring[hashValue] = node;

    cout << "Added "
         << node
         << " to ring\n";
}

string HashRing::getNode(string filename)
{
    size_t fileHash =
        hash<string>{}(filename);

    auto it =
        ring.lower_bound(fileHash);

    if(it == ring.end())
    {
        it = ring.begin();
    }

    return it->second;
}