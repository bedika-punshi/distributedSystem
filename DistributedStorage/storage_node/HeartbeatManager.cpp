#include "HeartbeatManager.h"

using namespace std;

HeartbeatManager::HeartbeatManager()
{
    nodeStatus["Node1"] = true;
    nodeStatus["Node2"] = true;
    nodeStatus["Node3"] = true;

    previousStatus["Node1"] = true;
    previousStatus["Node2"] = true;
    previousStatus["Node3"] = true;
}

void HeartbeatManager::markNodeDown(string node)
{
    nodeStatus[node] = false;
}

void HeartbeatManager::markNodeUp(string node)
{
    nodeStatus[node] = true;
}

bool HeartbeatManager::isNodeAlive(string node)
{
    return nodeStatus[node];
}

bool HeartbeatManager::hasNodeRecovered(string node)
{
    bool wasDown = (previousStatus.find(node) != previousStatus.end()) && !previousStatus[node];
    bool isNowUp = isNodeAlive(node);
    return wasDown && isNowUp;
}

void HeartbeatManager::updatePreviousStatus()
{
    previousStatus = nodeStatus;
}