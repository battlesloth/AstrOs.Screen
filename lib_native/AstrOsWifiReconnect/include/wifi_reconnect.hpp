#ifndef __WIFI_RECONNECT_HPP
#define __WIFI_RECONNECT_HPP

#include <cstdint>

// Every WiFi reconnect decision, as pure code: events in, actions out. The WiFi controller task feeds it ESP-IDF's
// events and its timer, and carries out each action it returns (lib_native/AstrOsWifiReconnect/README.md).

enum class WifiLinkState
{
    Off,
    Connecting,
    Connected
};

enum class WifiStep
{
    None,
    Connect,
    Disconnect,
    Scan,
    Wait
};

struct WifiAction
{
    WifiStep step = WifiStep::None;
    uint32_t timerMs = 0;         // Connect: the attempt limit; Wait: the wait; Disconnect and Scan: the guard
    uint32_t timerToken = 0;      // Connect, Wait, Disconnect and Scan: hand back to OnTimer when the timer fires
    bool stateChanged = false;    // State() differs from before this call: report it
    bool passwordRefused = false; // stopped on an unproven password: show the modal
    bool markProven = false;      // first join with an unproven password: store wifiProven = 1
};

namespace WifiReason // ESP-IDF's wifi_err_reason_t numbers; T-009 static_asserts each
{
    constexpr uint8_t FourWayHandshakeTimeout = 15;
    constexpr uint8_t BeaconTimeout = 200;
    constexpr uint8_t NoApFound = 201;
    constexpr uint8_t AuthFail = 202;
    constexpr uint8_t HandshakeTimeout = 204;
    constexpr uint8_t NoApFoundWithCompatibleSecurity = 210;
    constexpr uint8_t NoApFoundInAuthmodeThreshold = 211;
    constexpr uint8_t NoApFoundInRssiThreshold = 212;
} // namespace WifiReason

// The design's values (spec § T-009, § T-010), and the guards on our own disconnects and scans.
inline constexpr uint32_t kRetryWaitsMs[] = {1000, 2000, 4000, 8000}; // after failures 1 to 4 since a join or start
inline constexpr uint32_t kRetryWaitCapMs = 10000;                    // from the fifth failure on
inline constexpr uint32_t kAttemptLimitMs = 30000;                    // an attempt with no outcome is abandoned
inline constexpr uint32_t kDisconnectLimitMs = 5000; // our disconnect's event never came: carry on as if it had
inline constexpr uint32_t kScanLimitMs = 15000;      // the scan-done event never came: carry on as if it had
inline constexpr uint8_t kRefusalsToStop = 2;        // an unproven password stops on the second

bool IsPasswordRefusal(uint8_t reason);

class WifiReconnect
{
public:
    WifiAction Start(bool proven); // boot with a saved network, or a Connect press (proven = false)
    WifiAction ScanRequested();
    WifiAction OnScanDone();
    WifiAction OnDisconnected(uint8_t reason); // WIFI_EVENT_STA_DISCONNECTED
    WifiAction OnGotIp();                      // IP_EVENT_STA_GOT_IP
    WifiAction OnLostIp();                     // IP_EVENT_STA_LOST_IP
    WifiAction OnTimer(uint32_t token);        // the one timer fired
    WifiAction OnConnectCallFailed();          // esp_wifi_connect() returned an error: no event will come
    WifiAction OnDisconnectCallFailed();       // esp_wifi_disconnect() had nothing to disconnect: no event will come
    WifiLinkState State() const;

private:
    enum class Phase : uint8_t
    {
        Off,           // never started, or stopped on a refused password
        Attempting,    // esp_wifi_connect() in flight; the attempt limit's timer pending
        Waiting,       // the retry wait's timer pending
        Connected,     // got IP
        Disconnecting, // our own esp_wifi_disconnect(): its event (or the guard) is expected, then afterDisconnect_
        Scanning,      // a scan in flight: scan done (or the guard), then scanThen_
    };
    enum class AfterDisconnect : uint8_t
    {
        Connect,   // a Connect press (Start)
        Scan,      // a scan request, then Connect
        RetryWait, // the wait for failures_ (the attempt limit counted one)
    };

    enum class ScanThen : uint8_t
    {
        StayOff,
        StayConnected, // still joined: nothing to do
        Connect,       // not joined: attempt at once (a scan resets the waits)
        Reconnect,     // still associated, but a press or a lost IP needs a fresh join: disconnect, then Connect
    };

    template <typename Rule> WifiAction Reported(Rule rule);
    uint32_t NextToken();
    WifiAction BeginConnect();
    WifiAction BeginWait();
    WifiAction BeginDisconnect(AfterDisconnect then);
    WifiAction BeginScan(ScanThen then);
    WifiAction Failed();
    WifiAction Stopped();
    WifiAction Disconnected();
    WifiAction ScanDone();

    Phase phase_ = Phase::Off;
    AfterDisconnect afterDisconnect_ = AfterDisconnect::RetryWait;
    ScanThen scanThen_ = ScanThen::StayOff;
    WifiLinkState state_ = WifiLinkState::Off;
    uint32_t timerToken_ = 0; // the pending timer's token; 0: none pending
    uint32_t lastToken_ = 0;
    uint8_t failures_ = 0; // since the last join, start or scan
    uint8_t refusals_ = 0; // since the last start, with no join between
    bool proven_ = false;  // this password has joined before (wifiProven)
};

#endif
