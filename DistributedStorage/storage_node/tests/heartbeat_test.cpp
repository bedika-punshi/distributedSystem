#include "HeartbeatManager.h"

#include <gtest/gtest.h>

#include <atomic>

using namespace std;
using State = HeartbeatManager::State;
using Return = HeartbeatManager::Return;

struct HeartbeatTest : testing::Test
{
    map<string, bool> reachable{{"A", true}, {"B", true}};
    map<string, string> instance{{"A", "a1"}, {"B", "b1"}};
    vector<pair<string, Return>> returns;
    vector<string> downs;

    HeartbeatManager hb{chrono::milliseconds(5), 3,
        [this](const string& n, string& id) { id = instance.at(n); return reachable.at(n); },
        [this](const string& n, Return r) { returns.emplace_back(n, r); },
        [this](const string& n) { downs.push_back(n); }};

    void SetUp() override { hb.addNode("A"); hb.addNode("B"); }
};

TEST_F(HeartbeatTest, SuspectAfterOneMissDownAfterThree)
{
    EXPECT_EQ(hb.getState("A"), State::Suspect); // not contacted yet
    hb.tick();
    EXPECT_EQ(hb.getState("A"), State::Up);
    ASSERT_EQ(returns.size(), 2u);
    EXPECT_EQ(returns[0].second, Return::FirstContact);
    returns.clear();

    reachable["B"] = false;
    hb.tick();
    EXPECT_EQ(hb.getState("B"), State::Suspect);
    EXPECT_TRUE(hb.isNodeAlive("B"));
    hb.tick();
    EXPECT_EQ(hb.getState("B"), State::Suspect);
    EXPECT_TRUE(downs.empty());
    hb.tick();
    EXPECT_EQ(hb.getState("B"), State::Down);
    hb.tick();
    EXPECT_EQ(downs, vector<string>{"B"}); // reported once
    EXPECT_EQ(hb.getState("A"), State::Up);

    reachable["B"] = true;
    hb.tick();
    EXPECT_EQ(hb.getState("B"), State::Up);
    ASSERT_EQ(returns.size(), 1u);
    EXPECT_EQ(returns[0], make_pair(string("B"), Return::WasDown));
}

TEST_F(HeartbeatTest, MissesMustBeConsecutive)
{
    hb.tick();
    returns.clear();
    for(int i = 0; i < 5; ++i)
    {
        reachable["A"] = false; hb.tick(); hb.tick();
        reachable["A"] = true;  hb.tick();
    }
    EXPECT_TRUE(downs.empty());
    EXPECT_TRUE(returns.empty());
}

TEST_F(HeartbeatTest, DetectsFastRestart)
{
    hb.tick();
    returns.clear();
    instance["A"] = "a2"; // restarted between two pings
    hb.tick();
    ASSERT_EQ(returns.size(), 1u);
    EXPECT_EQ(returns[0], make_pair(string("A"), Return::Restarted));
}

TEST_F(HeartbeatTest, DataFailureOnlySuspects)
{
    hb.tick();
    returns.clear();
    for(int i = 0; i < 10; ++i) hb.reportFailure("A");
    EXPECT_EQ(hb.getState("A"), State::Suspect);
    hb.tick();
    EXPECT_EQ(hb.getState("A"), State::Up);
    EXPECT_TRUE(returns.empty());
}

TEST(Heartbeat, BackgroundThreadPingsPeriodically)
{
    atomic<int> pings{0};
    HeartbeatManager hb(chrono::milliseconds(5), 3,
                        [&](const string&, string& id) { id = "x"; ++pings; return true; },
                        nullptr, nullptr);
    hb.addNode("A");
    hb.start();
    for(int i = 0; i < 1000 && pings < 5; ++i)
    {
        this_thread::sleep_for(chrono::milliseconds(5));
        hb.reportFailure("A");
        hb.snapshot();
    }
    hb.stop();
    EXPECT_GE(pings, 5);
}
