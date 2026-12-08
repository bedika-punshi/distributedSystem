#ifndef HEARTBEAT_MANAGER_H
#define HEARTBEAT_MANAGER_H

#include <chrono>
#include <condition_variable>
#include <functional>
#include <map>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <thread>

// Failure detector: a background thread pings every node once per interval.
//
//   UP --1 miss--> SUSPECT --maxMisses consecutive misses--> DOWN
//   any state --answered ping--> UP
//
// A node that has not answered yet starts as SUSPECT.
class HeartbeatManager
{
public:
    enum class State { Up, Suspect, Down };

    // Why a node needs its data reconciled after it answered a ping.
    enum class Return
    {
        FirstContact, // first answer since the coordinator started
        Restarted,    // new process, although it was never declared DOWN
        WasDown
    };

    struct Status
    {
        State state = State::Suspect;
        int misses = 0;
        std::string instanceId; // empty until the first answer
        std::chrono::steady_clock::time_point lastSeen{};
    };

    using Ping = std::function<bool(const std::string& node, std::string& instanceId)>;
    using OnReturn = std::function<void(const std::string& node, Return reason)>;
    using OnDown = std::function<void(const std::string& node)>;

    // Callbacks run on the heartbeat thread and must not block.
    HeartbeatManager(std::chrono::milliseconds interval, int maxMisses, Ping ping,
                     OnReturn onReturn, OnDown onDown);
    ~HeartbeatManager();

    void start();
    void stop();

    void addNode(const std::string& node);
    void removeNode(const std::string& node);

    State getState(const std::string& node) const; // Down if unknown
    bool isNodeAlive(const std::string& node) const
    {
        return getState(node) != State::Down;
    }
    std::map<std::string, Status> snapshot() const;

    // A data call failed: prefer other replicas until the next ping decides.
    void reportFailure(const std::string& node);

    // One heartbeat round: ping all nodes in parallel, then update states.
    void tick();

private:
    const std::chrono::milliseconds interval;
    const int maxMisses;
    const Ping ping;
    const OnReturn onReturn;
    const OnDown onDown;

    mutable std::shared_mutex mutex;
    std::map<std::string, Status> nodes;

    std::mutex stopMutex;
    std::condition_variable stopSignal;
    bool stopping = false;
    std::thread worker;

    void apply(const std::string& node, bool answered, const std::string& instance);
};

const char* toString(HeartbeatManager::State state);

#endif
