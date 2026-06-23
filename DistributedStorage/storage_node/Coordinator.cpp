#include "Coordinator.h"

#include <functional>
#include <iostream>

using namespace std;

Coordinator::Coordinator()
{
    nodes.push_back(new StorageNode("Node1"));
    nodes.push_back(new StorageNode("Node2"));
    nodes.push_back(new StorageNode("Node3"));
}

StorageNode* Coordinator::getNode(string filename)
{
    size_t hashValue =
        hash<string>{}(filename);

    size_t index =
        hashValue % nodes.size();

    cout << filename
         << " hash = "
         << hashValue
         << " -> Node"
         << index + 1
         << endl;

    return nodes[index];
}