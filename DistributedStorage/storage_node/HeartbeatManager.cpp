#include "HeartbeatManager.h"

#include "Log.h"

#include <future>
#include <optional>
#include <vector>

using namespace std;

const char* toString(HeartbeatManager::State state)
{
    switch(state)
    {
    case HeartbeatManager::State::Up:      return "UP";
    case HeartbeatManager::State::Suspect: return "SUSPECT";
    case HeartbeatManager::State::Down:    break;
    }
    return "DOWN";
}

HeartbeatManager::HeartbeatManager(chrono::milliseconds interval, int maxMisses,
                                   Ping ping, OnReturn onReturn, OnDown onDown)
    : interval(interval), maxMisses(maxMisses), ping(std::move(ping)),
      onReturn(std::move(onReturn)), onDown(std::move(onDown))
{
}

HeartbeatManager::~HeartbeatManager() { stop(); }

void HeartbeatManager::start()
{
    worker = thread([this] {
        auto next = chrono::steady_clock::now();
        for(;;)
        {
            tick();
            // Fixed rate; after a slow round continue from now, do not burst.
            next = max(next + interval, chrono::steady_clock::now());
            unique_lock lock(stopMutex);
            if(stopSignal.wait_until(lock, next, [this] { return stopping; }))
            {
                return;
            }
        }
    });
}

void HeartbeatManager::stop()
{
    {
        lock_guard lock(stopMutex);
        stopping = true;
    }
    stopSignal.notify_all();
    if(worker.joinable()) worker.join();
}

void HeartbeatManager::addNode(const string& node)
{
    unique_lock lock(mutex);
    nodes.emplace(node, Status{});
}

void HeartbeatManager::removeNode(const string& node)
{
    unique_lock lock(mutex);
    nodes.erase(node);
}

HeartbeatManager::State HeartbeatManager::getState(const string& node) const
{
    shared_lock lock(mutex);
    auto it = nodes.find(node);
    return it == nodes.end() ? State::Down : it->second.state;
}

map<string, HeartbeatManager::Status> HeartbeatManager::snapshot() const
{
    shared_lock lock(mutex);
    return nodes;
}

void HeartbeatManager::reportFailure(const string& node)
{
    unique_lock lock(mutex);
    auto it = nodes.find(node);
    if(it != nodes.end() && it->second.state == State::Up)
    {
        it->second.state = State::Suspect;
    }
}

void HeartbeatManager::tick()
{
    struct Beat { bool answered = false; string instance; };
    vector<pair<string, future<Beat>>> beats;
    for(const auto& [node, status] : snapshot())
    {
        beats.emplace_back(node, async(launch::async, [this, name = node] {
            Beat beat;
            beat.answered = ping(name, beat.instance);
            return beat;
        }));
    }
    for(auto& [node, result] : beats)
    {
        const Beat beat = result.get();
        apply(node, beat.answered, beat.instance);
    }
}

void HeartbeatManager::apply(const string& node, bool answered,
                             const string& instance)
{
    optional<Return> returned;
    bool wentDown = false;
    {
        unique_lock lock(mutex);
        auto it = nodes.find(node);
        if(it == nodes.end()) return; // removed while we were pinging
        Status& status = it->second;
        const State before = status.state;

        if(answered)
        {
            if(before == State::Down) returned = Return::WasDown;
            else if(status.instanceId.empty()) returned = Return::FirstContact;
            else if(status.instanceId != instance) returned = Return::Restarted;
            status = {State::Up, 0, instance, chrono::steady_clock::now()};
        }
        else
        {
            ++status.misses;
            status.state = status.misses >= maxMisses ? State::Down : State::Suspect;
            wentDown = status.state == State::Down && before != State::Down;
        }
        if(status.state != before)
        {
            logInfo("heartbeat: " + node + " " + toString(before) + " -> " +
                    toString(status.state));
        }
    }
    if(wentDown && onDown) onDown(node);
    if(returned && onReturn) onReturn(node, *returned);
}
