#ifndef COORDINATOR_H
#define COORDINATOR_H

#include <vector>
#include <string>

#include "StorageNode.h"

using namespace std;

class Coordinator
{
private:

    vector<StorageNode*> nodes;

public:

    Coordinator();

    StorageNode* getNode(string filename);
};

#endif