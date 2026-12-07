#include <gtest/gtest.h>

#include <ostream>
#include <random>

#include <wifi_reconnect.hpp>

// The reconnect rules (T-008): spec § T-009 and § T-010, task file .docs/tasks/T-008-reconnect-rules.md.

void PrintTo(WifiStep step, std::ostream *os)
{
    static const char *const names[] = {"None", "Connect", "Disconnect", "Scan", "Wait"};
    *os << names[static_cast<int>(step)];
}

void PrintTo(WifiLinkState state, std::ostream *os)
{
    static const char *const names[] = {"Off", "Connecting", "Connected"};
    *os << names[static_cast<int>(state)];
}

namespace
{
    // ESP-IDF's WIFI_REASON_ASSOC_LEAVE: the disconnect event that follows our own esp_wifi_disconnect().
    constexpr uint8_t kAssocLeave = 8;

    // Start(proven), then join: the rules are Connected.
    WifiReconnect Joined(bool proven = true)
    {
        WifiReconnect r;
        r.Start(proven);
        r.OnGotIp();
        EXPECT_EQ(r.State(), WifiLinkState::Connected);
        return r;
    }
} // namespace

TEST(WifiReconnect, StartsOff)
{
    WifiReconnect r;
    EXPECT_EQ(r.State(), WifiLinkState::Off);
}

TEST(WifiReconnect, StartConnectsAtOnce)
{
    WifiReconnect r;
    WifiAction a = r.Start(true);
    EXPECT_EQ(a.step, WifiStep::Connect);
    EXPECT_EQ(a.timerMs, 30000u);
    EXPECT_NE(a.timerToken, 0u);
    EXPECT_TRUE(a.stateChanged);
    EXPECT_EQ(r.State(), WifiLinkState::Connecting);
}

TEST(WifiReconnect, GotIpConnects)
{
    WifiReconnect r;
    r.Start(true);
    WifiAction a = r.OnGotIp();
    EXPECT_EQ(a.step, WifiStep::None);
    EXPECT_TRUE(a.stateChanged);
    EXPECT_EQ(r.State(), WifiLinkState::Connected);
}

TEST(WifiReconnect, WaitsGrowThenCap)
{
    WifiReconnect r;
    r.Start(true);
    for (uint32_t ms : {1000u, 2000u, 4000u, 8000u, 10000u, 10000u, 10000u})
    {
        WifiAction wait = r.OnDisconnected(WifiReason::NoApFound);
        EXPECT_EQ(wait.step, WifiStep::Wait);
        EXPECT_EQ(wait.timerMs, ms);
        WifiAction retry = r.OnTimer(wait.timerToken);
        EXPECT_EQ(retry.step, WifiStep::Connect);
        EXPECT_EQ(retry.timerMs, 30000u);
    }
}

TEST(WifiReconnect, StateChangedOnlyOnChanges)
{
    WifiReconnect r;
    EXPECT_TRUE(r.Start(true).stateChanged);
    for (int i = 0; i < 7; i++)
    {
        WifiAction wait = r.OnDisconnected(WifiReason::NoApFound);
        EXPECT_FALSE(wait.stateChanged) << "failure " << i + 1;
        EXPECT_FALSE(r.OnTimer(wait.timerToken).stateChanged) << "retry " << i + 1;
    }
    EXPECT_EQ(r.State(), WifiLinkState::Connecting);
}

TEST(WifiReconnect, DropWaitsOneSecond)
{
    WifiReconnect r = Joined();
    WifiAction a = r.OnDisconnected(WifiReason::BeaconTimeout);
    EXPECT_EQ(a.step, WifiStep::Wait);
    EXPECT_EQ(a.timerMs, 1000u);
    EXPECT_TRUE(a.stateChanged);
    EXPECT_EQ(r.State(), WifiLinkState::Connecting);
}

TEST(WifiReconnect, GotIpResetsWaits)
{
    WifiReconnect r;
    r.Start(true);
    for (uint32_t ms : {1000u, 2000u, 4000u})
    {
        WifiAction wait = r.OnDisconnected(WifiReason::NoApFound);
        EXPECT_EQ(wait.timerMs, ms);
        r.OnTimer(wait.timerToken);
    }
    r.OnGotIp();
    WifiAction a = r.OnDisconnected(WifiReason::BeaconTimeout);
    EXPECT_EQ(a.step, WifiStep::Wait);
    EXPECT_EQ(a.timerMs, 1000u);
}

// The old bug: a budget of five retries per power-on, spent by short drops that each rejoined.
TEST(WifiReconnect, ShortDropsRejoinForever)
{
    WifiReconnect r = Joined();
    for (int round = 0; round < 100; round++)
    {
        WifiAction wait = r.OnDisconnected(WifiReason::BeaconTimeout);
        ASSERT_EQ(wait.step, WifiStep::Wait) << "round " << round;
        EXPECT_EQ(wait.timerMs, 1000u) << "round " << round;
        EXPECT_EQ(r.State(), WifiLinkState::Connecting) << "round " << round;
        EXPECT_EQ(r.OnTimer(wait.timerToken).step, WifiStep::Connect) << "round " << round;
        r.OnGotIp();
        ASSERT_EQ(r.State(), WifiLinkState::Connected) << "round " << round;
    }
}

TEST(WifiReconnect, AttemptLimitAbandons)
{
    WifiReconnect r;
    WifiAction connect = r.Start(true);
    EXPECT_EQ(r.OnTimer(connect.timerToken).step, WifiStep::Disconnect);
    WifiAction a = r.OnDisconnected(kAssocLeave);
    EXPECT_EQ(a.step, WifiStep::Wait);
    EXPECT_EQ(a.timerMs, 1000u);
}

TEST(WifiReconnect, ConnectCallFailedCountsAsFailure)
{
    WifiReconnect r;
    r.Start(true);
    WifiAction a = r.OnConnectCallFailed();
    EXPECT_EQ(a.step, WifiStep::Wait);
    EXPECT_EQ(a.timerMs, 1000u);
}

TEST(WifiReconnect, StaleTimerIsIgnored)
{
    WifiReconnect r;
    uint32_t t1 = r.Start(true).timerToken;
    uint32_t t2 = r.OnDisconnected(WifiReason::NoApFound).timerToken;
    EXPECT_NE(t1, t2);
    EXPECT_EQ(r.OnTimer(t1).step, WifiStep::None);
    WifiAction retry = r.OnTimer(t2);
    EXPECT_EQ(retry.step, WifiStep::Connect);
    r.OnGotIp();
    EXPECT_EQ(r.OnTimer(retry.timerToken).step, WifiStep::None);
    EXPECT_EQ(r.State(), WifiLinkState::Connected);
}

TEST(WifiReconnect, ConnectPressWhileConnected)
{
    WifiReconnect r = Joined();
    WifiAction a = r.Start(false);
    EXPECT_EQ(a.step, WifiStep::Disconnect);
    EXPECT_TRUE(a.stateChanged);
    EXPECT_EQ(r.State(), WifiLinkState::Connecting);
    WifiAction b = r.OnDisconnected(kAssocLeave);
    EXPECT_EQ(b.step, WifiStep::Connect);
    EXPECT_EQ(b.timerMs, 30000u);
}

TEST(WifiReconnect, ConnectPressDuringAttempt)
{
    WifiReconnect r;
    r.Start(true);
    EXPECT_EQ(r.Start(false).step, WifiStep::Disconnect);
    EXPECT_EQ(r.OnDisconnected(kAssocLeave).step, WifiStep::Connect);
}

TEST(WifiReconnect, ConnectPressWhileWaiting)
{
    WifiReconnect r;
    r.Start(true);
    WifiAction wait;
    for (int i = 0; i < 3; i++)
    {
        wait = r.OnDisconnected(WifiReason::NoApFound);
        if (i < 2)
        {
            r.OnTimer(wait.timerToken);
        }
    }
    ASSERT_EQ(wait.step, WifiStep::Wait);
    WifiAction a = r.Start(false);
    EXPECT_EQ(a.step, WifiStep::Connect);
    EXPECT_EQ(a.timerMs, 30000u);
    EXPECT_EQ(r.OnTimer(wait.timerToken).step, WifiStep::None);        // the dropped wait
    EXPECT_EQ(r.OnDisconnected(WifiReason::NoApFound).timerMs, 1000u); // the press reset the waits
}

TEST(WifiReconnect, DisconnectCallFailedActsAsTheEvent)
{
    WifiReconnect r = Joined();
    ASSERT_EQ(r.Start(true).step, WifiStep::Disconnect);
    EXPECT_EQ(r.OnDisconnectCallFailed().step, WifiStep::Connect);
}

// Beyond the task's list: builder decisions T-009 relies on.

TEST(WifiReconnect, ConnectPressWhileDisconnectingConnectsAfterTheEvent)
{
    WifiReconnect r;
    WifiAction connect = r.Start(true);
    ASSERT_EQ(r.OnTimer(connect.timerToken).step, WifiStep::Disconnect); // the attempt limit
    EXPECT_EQ(r.Start(false).step, WifiStep::None);
    WifiAction a = r.OnDisconnected(kAssocLeave);
    EXPECT_EQ(a.step, WifiStep::Connect); // not the abandoned attempt's wait
    EXPECT_EQ(a.timerMs, 30000u);
}

TEST(WifiReconnect, LostIpWhileConnectedRejoins)
{
    WifiReconnect r = Joined();
    WifiAction a = r.OnLostIp();
    EXPECT_EQ(a.step, WifiStep::Disconnect);
    EXPECT_TRUE(a.stateChanged);
    EXPECT_EQ(r.State(), WifiLinkState::Connecting);
    WifiAction b = r.OnDisconnected(kAssocLeave);
    EXPECT_EQ(b.step, WifiStep::Wait);
    EXPECT_EQ(b.timerMs, 1000u);
}

TEST(WifiReconnect, LostIpWhileWaitingIsIgnored)
{
    WifiReconnect r = Joined();
    WifiAction wait = r.OnDisconnected(WifiReason::BeaconTimeout);
    ASSERT_EQ(wait.step, WifiStep::Wait);
    WifiAction a = r.OnLostIp(); // ESP-IDF sends it about 120 s after any drop
    EXPECT_EQ(a.step, WifiStep::None);
    EXPECT_FALSE(a.stateChanged);
    EXPECT_EQ(r.OnTimer(wait.timerToken).step, WifiStep::Connect); // the wait still stands
}

TEST(WifiReconnect, DisconnectWhileWaitingIsIgnored)
{
    WifiReconnect r = Joined();
    WifiAction wait = r.OnDisconnected(WifiReason::BeaconTimeout);
    WifiAction a = r.OnDisconnected(WifiReason::NoApFound); // no attempt in flight: a stray event
    EXPECT_EQ(a.step, WifiStep::None);
    EXPECT_FALSE(a.stateChanged);
    EXPECT_EQ(r.OnTimer(wait.timerToken).step, WifiStep::Connect);     // the wait still stands
    EXPECT_EQ(r.OnDisconnected(WifiReason::NoApFound).timerMs, 2000u); // failure 2: the stray didn't count
}

TEST(WifiReconnect, GotIpOutsideAnAttemptIsIgnored)
{
    WifiReconnect off;
    EXPECT_EQ(off.OnGotIp().step, WifiStep::None);
    EXPECT_EQ(off.State(), WifiLinkState::Off);

    WifiReconnect waiting = Joined();
    waiting.OnDisconnected(WifiReason::BeaconTimeout);
    WifiAction a = waiting.OnGotIp();
    EXPECT_FALSE(a.stateChanged);
    EXPECT_FALSE(a.markProven);
    EXPECT_EQ(waiting.State(), WifiLinkState::Connecting);
}

TEST(WifiReconnect, ScanWhileConnectedKeepsTheConnection)
{
    WifiReconnect r = Joined();
    WifiAction a = r.ScanRequested();
    EXPECT_EQ(a.step, WifiStep::Scan);
    EXPECT_FALSE(a.stateChanged);
    EXPECT_EQ(r.State(), WifiLinkState::Connected);
    WifiAction b = r.OnScanDone();
    EXPECT_EQ(b.step, WifiStep::None);
    EXPECT_FALSE(b.stateChanged);
    EXPECT_EQ(r.State(), WifiLinkState::Connected);
    EXPECT_EQ(r.OnDisconnected(WifiReason::BeaconTimeout).timerMs, 1000u); // still joined: a drop as usual
}

TEST(WifiReconnect, ScanWhileWaitingPausesThenConnects)
{
    WifiReconnect r;
    r.Start(true);
    WifiAction wait = r.OnDisconnected(WifiReason::NoApFound);
    EXPECT_EQ(r.ScanRequested().step, WifiStep::Scan);
    EXPECT_EQ(r.OnTimer(wait.timerToken).step, WifiStep::None);
    WifiAction a = r.OnScanDone();
    EXPECT_EQ(a.step, WifiStep::Connect);
    EXPECT_EQ(a.timerMs, 30000u);
    EXPECT_EQ(r.State(), WifiLinkState::Connecting);
}

TEST(WifiReconnect, ScanDuringAttemptDisconnectsFirst)
{
    WifiReconnect r;
    r.Start(true);
    EXPECT_EQ(r.ScanRequested().step, WifiStep::Disconnect);
    EXPECT_EQ(r.OnDisconnected(kAssocLeave).step, WifiStep::Scan);
    EXPECT_EQ(r.OnScanDone().step, WifiStep::Connect);
}

TEST(WifiReconnect, ScanResetsWaits)
{
    WifiReconnect r;
    r.Start(true);
    for (uint32_t ms : {1000u, 2000u, 4000u, 8000u})
    {
        WifiAction wait = r.OnDisconnected(WifiReason::NoApFound);
        EXPECT_EQ(wait.timerMs, ms);
        if (ms != 8000u)
        {
            r.OnTimer(wait.timerToken);
        }
    }
    r.ScanRequested();
    ASSERT_EQ(r.OnScanDone().step, WifiStep::Connect);
    EXPECT_EQ(r.OnDisconnected(WifiReason::NoApFound).timerMs, 1000u);
}

TEST(WifiReconnect, ScanWhileOff)
{
    WifiReconnect r;
    WifiAction a = r.ScanRequested();
    EXPECT_EQ(a.step, WifiStep::Scan);
    EXPECT_FALSE(a.stateChanged);
    EXPECT_EQ(r.OnScanDone().step, WifiStep::None);
    EXPECT_EQ(r.State(), WifiLinkState::Off);
}

TEST(WifiReconnect, SecondScanRequestIsIgnored)
{
    WifiReconnect r;
    ASSERT_EQ(r.ScanRequested().step, WifiStep::Scan);
    EXPECT_EQ(r.ScanRequested().step, WifiStep::None);
    EXPECT_EQ(r.OnScanDone().step, WifiStep::None);
    EXPECT_EQ(r.State(), WifiLinkState::Off);
}

TEST(WifiReconnect, StartDuringScanConnectsAfterIt)
{
    WifiReconnect r;
    ASSERT_EQ(r.ScanRequested().step, WifiStep::Scan);
    WifiAction a = r.Start(false);
    EXPECT_EQ(a.step, WifiStep::None);
    EXPECT_TRUE(a.stateChanged); // the press shows at once
    EXPECT_EQ(r.State(), WifiLinkState::Connecting);
    WifiAction b = r.OnScanDone();
    EXPECT_EQ(b.step, WifiStep::Connect);
    EXPECT_FALSE(b.stateChanged);
}

// Beyond the task's list: something changes during a scan.

TEST(WifiReconnect, ConnectPressDuringConnectedScanReconnectsAfterIt)
{
    WifiReconnect r = Joined();
    r.ScanRequested();
    WifiAction a = r.Start(false);
    EXPECT_EQ(a.step, WifiStep::None);
    EXPECT_TRUE(a.stateChanged);
    EXPECT_EQ(r.OnScanDone().step, WifiStep::Disconnect); // still joined to the old network
    EXPECT_EQ(r.OnDisconnected(kAssocLeave).step, WifiStep::Connect);
}

TEST(WifiReconnect, DropDuringConnectedScanConnectsAfterIt)
{
    WifiReconnect r = Joined();
    r.ScanRequested();
    WifiAction a = r.OnDisconnected(WifiReason::BeaconTimeout);
    EXPECT_EQ(a.step, WifiStep::None); // no attempt while the scan runs
    EXPECT_TRUE(a.stateChanged);
    EXPECT_EQ(r.State(), WifiLinkState::Connecting);
    EXPECT_EQ(r.OnScanDone().step, WifiStep::Connect); // at once: a scan resets the waits
}

TEST(WifiReconnect, LostIpDuringConnectedScanReconnectsAfterIt)
{
    WifiReconnect r = Joined();
    r.ScanRequested();
    WifiAction a = r.OnLostIp();
    EXPECT_EQ(a.step, WifiStep::None);
    EXPECT_TRUE(a.stateChanged);
    EXPECT_EQ(r.OnScanDone().step, WifiStep::Disconnect);
    EXPECT_EQ(r.OnDisconnected(kAssocLeave).step, WifiStep::Connect);
}

TEST(WifiReconnect, ScanRequestDuringOurDisconnectScansThenConnects)
{
    WifiReconnect r = Joined();
    ASSERT_EQ(r.OnLostIp().step, WifiStep::Disconnect);
    EXPECT_EQ(r.ScanRequested().step, WifiStep::None);
    EXPECT_EQ(r.Start(false).step, WifiStep::None); // a press after the scan request keeps the scan
    EXPECT_EQ(r.OnDisconnected(kAssocLeave).step, WifiStep::Scan);
    EXPECT_EQ(r.OnScanDone().step, WifiStep::Connect);
}

TEST(WifiReconnect, PasswordReasons)
{
    for (uint8_t reason : {WifiReason::FourWayHandshakeTimeout, WifiReason::AuthFail, WifiReason::HandshakeTimeout})
    {
        EXPECT_TRUE(IsPasswordRefusal(reason)) << int(reason);
    }
    for (uint8_t reason : {uint8_t{2}, kAssocLeave, WifiReason::BeaconTimeout, WifiReason::NoApFound,
                           WifiReason::NoApFoundWithCompatibleSecurity, WifiReason::NoApFoundInAuthmodeThreshold,
                           WifiReason::NoApFoundInRssiThreshold})
    {
        EXPECT_FALSE(IsPasswordRefusal(reason)) << int(reason);
    }
}

TEST(WifiReconnect, UnprovenStopsAfterTwoRefusals)
{
    WifiReconnect r;
    r.Start(false);
    WifiAction wait = r.OnDisconnected(WifiReason::FourWayHandshakeTimeout);
    EXPECT_EQ(wait.step, WifiStep::Wait);
    EXPECT_EQ(wait.timerMs, 1000u);
    EXPECT_FALSE(wait.passwordRefused);
    r.OnTimer(wait.timerToken);
    WifiAction a = r.OnDisconnected(WifiReason::HandshakeTimeout);
    EXPECT_EQ(a.step, WifiStep::None);
    EXPECT_TRUE(a.passwordRefused);
    EXPECT_TRUE(a.stateChanged);
    EXPECT_EQ(r.State(), WifiLinkState::Off);
}

TEST(WifiReconnect, NotFoundNeitherCountsNorResets)
{
    WifiReconnect r;
    r.Start(false);
    WifiAction a = r.OnDisconnected(WifiReason::FourWayHandshakeTimeout);
    r.OnTimer(a.timerToken);
    a = r.OnDisconnected(WifiReason::NoApFound);
    EXPECT_EQ(a.step, WifiStep::Wait);
    EXPECT_FALSE(a.passwordRefused);
    r.OnTimer(a.timerToken);
    a = r.OnDisconnected(WifiReason::AuthFail);
    EXPECT_EQ(a.step, WifiStep::None);
    EXPECT_TRUE(a.passwordRefused);
    EXPECT_EQ(r.State(), WifiLinkState::Off);
}

TEST(WifiReconnect, UnprovenJoinMarksProven)
{
    WifiReconnect r;
    r.Start(false);
    EXPECT_TRUE(r.OnGotIp().markProven);
    WifiAction a = r.OnDisconnected(WifiReason::BeaconTimeout);
    for (int i = 0; i < 5; i++)
    {
        ASSERT_EQ(a.step, WifiStep::Wait) << "refusal " << i;
        r.OnTimer(a.timerToken);
        a = r.OnDisconnected(WifiReason::FourWayHandshakeTimeout);
        EXPECT_FALSE(a.passwordRefused) << "refusal " << i + 1;
        EXPECT_NE(r.State(), WifiLinkState::Off) << "refusal " << i + 1;
    }
    r.OnTimer(a.timerToken);
    EXPECT_FALSE(r.OnGotIp().markProven); // once
}

TEST(WifiReconnect, ProvenJoinDoesNotMarkProven)
{
    WifiReconnect r;
    r.Start(true);
    EXPECT_FALSE(r.OnGotIp().markProven);
}

TEST(WifiReconnect, NewStartResetsRefusals)
{
    WifiReconnect r;
    r.Start(false);
    ASSERT_EQ(r.OnDisconnected(WifiReason::AuthFail).step, WifiStep::Wait); // refusal 1
    ASSERT_EQ(r.Start(false).step, WifiStep::Connect);
    WifiAction a = r.OnDisconnected(WifiReason::AuthFail); // refusal 1 again
    EXPECT_EQ(a.step, WifiStep::Wait);
    EXPECT_EQ(r.State(), WifiLinkState::Connecting);
    r.OnTimer(a.timerToken);
    WifiAction b = r.OnDisconnected(WifiReason::AuthFail);
    EXPECT_TRUE(b.passwordRefused);
    EXPECT_EQ(r.State(), WifiLinkState::Off);
}

TEST(WifiReconnect, StoppedStaysOffUntilStart)
{
    WifiReconnect r;
    WifiAction connect = r.Start(false);
    WifiAction wait = r.OnDisconnected(WifiReason::AuthFail);
    WifiAction retry = r.OnTimer(wait.timerToken);
    ASSERT_TRUE(r.OnDisconnected(WifiReason::AuthFail).passwordRefused);
    for (uint32_t token : {connect.timerToken, wait.timerToken, retry.timerToken, 0u, 12345u})
    {
        EXPECT_EQ(r.OnTimer(token).step, WifiStep::None) << "token " << token;
    }
    EXPECT_EQ(r.OnDisconnected(WifiReason::NoApFound).step, WifiStep::None);
    EXPECT_EQ(r.OnLostIp().step, WifiStep::None);
    EXPECT_EQ(r.OnGotIp().step, WifiStep::None);
    EXPECT_EQ(r.OnConnectCallFailed().step, WifiStep::None);
    EXPECT_EQ(r.OnDisconnectCallFailed().step, WifiStep::None);
    EXPECT_EQ(r.OnScanDone().step, WifiStep::None);
    EXPECT_EQ(r.State(), WifiLinkState::Off);
    WifiAction a = r.Start(false);
    EXPECT_EQ(a.step, WifiStep::Connect);
    EXPECT_TRUE(a.stateChanged);
}

// The other thing the bench can't show: a proven network never reaches Off by itself.
TEST(WifiReconnect, ProvenNeverStops)
{
    WifiReconnect r;
    r.Start(true);
    const uint8_t reasons[] = {WifiReason::FourWayHandshakeTimeout, WifiReason::NoApFound,     WifiReason::AuthFail,
                               WifiReason::HandshakeTimeout,        WifiReason::BeaconTimeout, 2};
    for (int i = 0; i < 1000; i++)
    {
        WifiAction wait = r.OnDisconnected(reasons[i % 6]);
        ASSERT_EQ(wait.step, WifiStep::Wait) << "failure " << i + 1;
        ASSERT_FALSE(wait.passwordRefused) << "failure " << i + 1;
        if (i >= 4)
        {
            ASSERT_EQ(wait.timerMs, 10000u) << "failure " << i + 1;
        }
        ASSERT_EQ(r.OnTimer(wait.timerToken).step, WifiStep::Connect) << "failure " << i + 1;
        ASSERT_NE(r.State(), WifiLinkState::Off) << "failure " << i + 1;
    }
}

// From the final review: rules the task names that no test pinned.

TEST(WifiReconnect, ConnectPressFromProvenNetworkIsUnproven)
{
    WifiReconnect r = Joined(true);
    ASSERT_EQ(r.Start(false).step, WifiStep::Disconnect);
    ASSERT_EQ(r.OnDisconnected(kAssocLeave).step, WifiStep::Connect);
    WifiAction wait = r.OnDisconnected(WifiReason::FourWayHandshakeTimeout);
    ASSERT_EQ(wait.step, WifiStep::Wait);
    r.OnTimer(wait.timerToken);
    WifiAction a = r.OnDisconnected(WifiReason::HandshakeTimeout);
    EXPECT_TRUE(a.passwordRefused);
    EXPECT_EQ(r.State(), WifiLinkState::Off);
}

TEST(WifiReconnect, ConnectPressFromProvenNetworkMarksTheNewPasswordProven)
{
    WifiReconnect r = Joined(true);
    r.Start(false);
    r.OnDisconnected(kAssocLeave);
    EXPECT_TRUE(r.OnGotIp().markProven);
}

TEST(WifiReconnect, StaleAttemptTimerAfterConnectPressIsIgnored)
{
    WifiReconnect r;
    uint32_t attempt = r.Start(true).timerToken;
    ASSERT_EQ(r.Start(false).step, WifiStep::Disconnect);
    EXPECT_EQ(r.OnTimer(attempt).step, WifiStep::None); // already queued when the press came
    EXPECT_EQ(r.OnDisconnected(kAssocLeave).step, WifiStep::Connect);
}

TEST(WifiReconnect, StaleAttemptTimerAfterScanRequestIsIgnored)
{
    WifiReconnect r;
    uint32_t attempt = r.Start(true).timerToken;
    ASSERT_EQ(r.ScanRequested().step, WifiStep::Disconnect);
    EXPECT_EQ(r.OnTimer(attempt).step, WifiStep::None);
    EXPECT_EQ(r.OnDisconnected(kAssocLeave).step, WifiStep::Scan);
}

TEST(WifiReconnect, RefusalReasonOnOurDisconnectDoesNotCount)
{
    WifiReconnect r;
    r.Start(false);
    WifiAction wait = r.OnDisconnected(WifiReason::FourWayHandshakeTimeout); // refusal 1
    ASSERT_EQ(r.OnTimer(wait.timerToken).step, WifiStep::Connect);
    ASSERT_EQ(r.ScanRequested().step, WifiStep::Disconnect);
    WifiAction a = r.OnDisconnected(WifiReason::FourWayHandshakeTimeout); // ours, whatever its reason
    EXPECT_EQ(a.step, WifiStep::Scan);
    EXPECT_FALSE(a.passwordRefused);
    EXPECT_NE(r.State(), WifiLinkState::Off);
}

// Guard timers (Contract amended by Jeff, 2026-12-07): a Disconnect or a Scan whose event never comes can't leave the
// rules stuck.

TEST(WifiReconnect, DisconnectGuardActsAsTheEvent)
{
    WifiReconnect r = Joined();
    WifiAction disconnect = r.Start(false);
    ASSERT_EQ(disconnect.step, WifiStep::Disconnect);
    EXPECT_EQ(disconnect.timerMs, 5000u);
    EXPECT_NE(disconnect.timerToken, 0u);
    EXPECT_EQ(r.OnTimer(disconnect.timerToken).step, WifiStep::Connect); // no event came
}

TEST(WifiReconnect, AbandonWithNoDisconnectEventStillRetries)
{
    WifiReconnect r;
    WifiAction connect = r.Start(true); // the attempt's own event was lost
    WifiAction disconnect = r.OnTimer(connect.timerToken);
    ASSERT_EQ(disconnect.step, WifiStep::Disconnect);
    WifiAction wait = r.OnTimer(disconnect.timerToken); // and an idle station's disconnect posted none
    EXPECT_EQ(wait.step, WifiStep::Wait);
    EXPECT_EQ(wait.timerMs, 1000u);
}

TEST(WifiReconnect, LateDisconnectEventAfterTheGuardOnlyCostsARetry)
{
    WifiReconnect r = Joined();
    WifiAction disconnect = r.Start(false);
    ASSERT_EQ(r.OnTimer(disconnect.timerToken).step, WifiStep::Connect);
    WifiAction wait = r.OnDisconnected(kAssocLeave); // ours, late: taken as the new attempt's failure
    EXPECT_EQ(wait.step, WifiStep::Wait);
    EXPECT_EQ(wait.timerMs, 1000u);
    EXPECT_EQ(r.OnTimer(wait.timerToken).step, WifiStep::Connect);
}

TEST(WifiReconnect, ScanGuardActsAsScanDone)
{
    WifiReconnect joined = Joined();
    WifiAction scan = joined.ScanRequested();
    ASSERT_EQ(scan.step, WifiStep::Scan);
    EXPECT_EQ(scan.timerMs, 15000u);
    EXPECT_NE(scan.timerToken, 0u);
    EXPECT_EQ(joined.OnTimer(scan.timerToken).step, WifiStep::None);
    EXPECT_EQ(joined.State(), WifiLinkState::Connected);
    EXPECT_EQ(joined.OnDisconnected(WifiReason::BeaconTimeout).timerMs, 1000u); // joined again, not still scanning

    WifiReconnect waiting;
    waiting.Start(true);
    waiting.OnDisconnected(WifiReason::NoApFound);
    WifiAction scan2 = waiting.ScanRequested();
    EXPECT_EQ(waiting.OnTimer(scan2.timerToken).step, WifiStep::Connect);
}

TEST(WifiReconnect, LateScanDoneAfterTheGuardIsIgnored)
{
    WifiReconnect r;
    r.Start(true);
    r.OnDisconnected(WifiReason::NoApFound);
    WifiAction scan = r.ScanRequested();
    WifiAction connect = r.OnTimer(scan.timerToken);
    ASSERT_EQ(connect.step, WifiStep::Connect);
    EXPECT_EQ(r.OnScanDone().step, WifiStep::None);                      // late
    EXPECT_EQ(r.OnTimer(connect.timerToken).step, WifiStep::Disconnect); // the attempt's limit still stands
}

// The carry-out rule: a scan that fails to start feeds OnScanDone() at once.
TEST(WifiReconnect, FailedScanStartRecoversThroughScanDone)
{
    WifiReconnect r = Joined();
    ASSERT_EQ(r.ScanRequested().step, WifiStep::Scan);
    EXPECT_EQ(r.OnScanDone().step, WifiStep::None); // esp_wifi_scan_start() failed
    EXPECT_EQ(r.State(), WifiLinkState::Connected);
    EXPECT_EQ(r.Start(false).step, WifiStep::Disconnect); // presses work again
}

// The promise behind the guard timers: while Connecting, a timer is always running that moves the rules on, so no order
// or loss of events can strand them. Random event sequences, carried out the way T-009's caller will.
TEST(WifiReconnect, ConnectingAlwaysHasATimerThatMovesItOn)
{
    constexpr uint8_t kReasons[] = {
        kAssocLeave,          WifiReason::FourWayHandshakeTimeout, WifiReason::BeaconTimeout, WifiReason::NoApFound,
        WifiReason::AuthFail, WifiReason::HandshakeTimeout};
    std::mt19937 rng(20261207); // fixed seed: the same sequences every run
    for (int sequence = 0; sequence < 2000; ++sequence)
    {
        WifiReconnect r;
        uint32_t timer = 0; // the running timer's token, 0 if none; every step but None replaces it
        for (int event = 0; event < 60; ++event)
        {
            WifiAction a;
            switch (rng() % 12)
            {
            case 0:
                a = r.Start(true);
                break;
            case 1:
                a = r.Start(false);
                break;
            case 2:
                a = r.ScanRequested();
                break;
            case 3:
                a = r.OnScanDone();
                break;
            case 4:
                a = r.OnDisconnected(kReasons[rng() % std::size(kReasons)]);
                break;
            case 5:
                a = r.OnGotIp();
                break;
            case 6:
                a = r.OnLostIp();
                break;
            case 7:
            case 8: // the timer fires
            {
                const uint32_t fired = timer;
                timer = 0;
                a = r.OnTimer(fired);
                break;
            }
            case 9:
                a = r.OnTimer(timer - 1); // a stale token
                break;
            case 10:
                a = r.OnConnectCallFailed();
                break;
            default:
                a = r.OnDisconnectCallFailed();
                break;
            }
            if (a.step != WifiStep::None)
            {
                timer = a.timerToken;
            }
            if (r.State() == WifiLinkState::Connecting)
            {
                ASSERT_NE(timer, 0u) << "sequence " << sequence << ", event " << event;
                WifiReconnect probe = r;
                ASSERT_NE(probe.OnTimer(timer).step, WifiStep::None) << "sequence " << sequence << ", event " << event;
            }
        }
    }
}
