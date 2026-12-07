#include "wifi_reconnect.hpp"

#include <iterator>

bool IsPasswordRefusal(uint8_t reason)
{
    return reason == WifiReason::FourWayHandshakeTimeout || reason == WifiReason::AuthFail ||
           reason == WifiReason::HandshakeTimeout;
}

// Runs one rule and sets stateChanged from State() before and after it, so no rule can forget to.
template <typename Rule> WifiAction WifiReconnect::Reported(Rule rule)
{
    const WifiLinkState before = state_;
    WifiAction action = rule();
    action.stateChanged = state_ != before;
    return action;
}

// A fresh token for the timer about to start; any earlier token goes stale.
uint32_t WifiReconnect::NextToken()
{
    if (++lastToken_ == 0) // 0 means "no timer"
    {
        ++lastToken_;
    }
    timerToken_ = lastToken_;
    return timerToken_;
}

WifiAction WifiReconnect::BeginConnect()
{
    phase_ = Phase::Attempting;
    state_ = WifiLinkState::Connecting;
    WifiAction action;
    action.step = WifiStep::Connect;
    action.timerMs = kAttemptLimitMs;
    action.timerToken = NextToken();
    return action;
}

// The wait after failure number failures_ (1 or more).
WifiAction WifiReconnect::BeginWait()
{
    phase_ = Phase::Waiting;
    state_ = WifiLinkState::Connecting;
    WifiAction action;
    action.step = WifiStep::Wait;
    action.timerMs = failures_ <= std::size(kRetryWaitsMs) ? kRetryWaitsMs[failures_ - 1] : kRetryWaitCapMs;
    action.timerToken = NextToken();
    return action;
}

WifiAction WifiReconnect::BeginDisconnect(AfterDisconnect then)
{
    phase_ = Phase::Disconnecting;
    afterDisconnect_ = then;
    state_ = WifiLinkState::Connecting;
    WifiAction action;
    action.step = WifiStep::Disconnect;
    action.timerMs = kDisconnectLimitMs;
    action.timerToken = NextToken();
    return action;
}

WifiAction WifiReconnect::BeginScan(ScanThen then)
{
    phase_ = Phase::Scanning;
    scanThen_ = then;
    WifiAction action;
    action.step = WifiStep::Scan;
    action.timerMs = kScanLimitMs;
    action.timerToken = NextToken();
    return action;
}

// One more failure, then its wait.
WifiAction WifiReconnect::Failed()
{
    timerToken_ = 0;
    if (failures_ < UINT8_MAX)
    {
        ++failures_;
    }
    return BeginWait();
}

// An unproven password refused twice: stop until the next Start.
WifiAction WifiReconnect::Stopped()
{
    phase_ = Phase::Off;
    state_ = WifiLinkState::Off;
    timerToken_ = 0;
    WifiAction action;
    action.passwordRefused = true;
    return action;
}

// Our own disconnect is done (its event came, or there was nothing to disconnect): what it was for.
WifiAction WifiReconnect::Disconnected()
{
    switch (afterDisconnect_)
    {
    case AfterDisconnect::Connect:
        return BeginConnect();
    case AfterDisconnect::Scan:
        return BeginScan(ScanThen::Connect);
    default:
        return BeginWait();
    }
}

// The scan is over (its event came, it failed to start, or the guard fired): what comes after it.
WifiAction WifiReconnect::ScanDone()
{
    switch (scanThen_)
    {
    case ScanThen::StayOff:
        phase_ = Phase::Off;
        return WifiAction{};
    case ScanThen::StayConnected:
        phase_ = Phase::Connected;
        return WifiAction{};
    case ScanThen::Reconnect:
        return BeginDisconnect(AfterDisconnect::Connect);
    default:
        return BeginConnect();
    }
}

WifiAction WifiReconnect::Start(bool proven)
{
    return Reported(
        [&]
        {
            proven_ = proven;
            failures_ = 0;
            refusals_ = 0;
            switch (phase_)
            {
            case Phase::Attempting:
            case Phase::Connected:
                return BeginDisconnect(AfterDisconnect::Connect);
            case Phase::Disconnecting:
                if (afterDisconnect_ != AfterDisconnect::Scan) // a scan asked for first still runs, then connects
                {
                    afterDisconnect_ = AfterDisconnect::Connect;
                }
                return WifiAction{};
            case Phase::Scanning: // after the scan; the press shows at once
                scanThen_ = scanThen_ == ScanThen::StayConnected || scanThen_ == ScanThen::Reconnect
                                ? ScanThen::Reconnect
                                : ScanThen::Connect;
                state_ = WifiLinkState::Connecting;
                return WifiAction{};
            default: // Off, Waiting: at once (a wait's token goes stale)
                return BeginConnect();
            }
        });
}

// A scan resets the waits (not the refusal count). One scan at a time.
WifiAction WifiReconnect::ScanRequested()
{
    return Reported(
        [&]
        {
            switch (phase_)
            {
            case Phase::Off:
                return BeginScan(ScanThen::StayOff);
            case Phase::Connected: // ESP-IDF scans without dropping the connection
                return BeginScan(ScanThen::StayConnected);
            case Phase::Waiting: // the wait is dropped
                failures_ = 0;
                return BeginScan(ScanThen::Connect);
            case Phase::Attempting: // esp_wifi_scan_start() fails during an attempt
                failures_ = 0;
                return BeginDisconnect(AfterDisconnect::Scan);
            case Phase::Disconnecting:
                failures_ = 0;
                afterDisconnect_ = AfterDisconnect::Scan;
                return WifiAction{};
            default: // Scanning
                return WifiAction{};
            }
        });
}

WifiAction WifiReconnect::OnScanDone()
{
    return Reported(
        [&]
        {
            if (phase_ != Phase::Scanning)
            {
                return WifiAction{};
            }
            timerToken_ = 0;
            return ScanDone();
        });
}

WifiAction WifiReconnect::OnDisconnected(uint8_t reason)
{
    return Reported(
        [&]
        {
            switch (phase_)
            {
            case Phase::Attempting:
                if (!proven_ && IsPasswordRefusal(reason) && ++refusals_ >= kRefusalsToStop)
                {
                    return Stopped();
                }
                return Failed();
            case Phase::Connected: // a drop: failure 1
                failures_ = 0;
                return Failed();
            case Phase::Disconnecting: // expected: ours, so neither a failure nor a refusal
                return Disconnected();
            case Phase::Scanning: // still joined when the scan began: dropped, so connect after it
                if (scanThen_ == ScanThen::StayConnected || scanThen_ == ScanThen::Reconnect)
                {
                    scanThen_ = ScanThen::Connect;
                    state_ = WifiLinkState::Connecting;
                }
                return WifiAction{};
            default:
                return WifiAction{};
            }
        });
}

WifiAction WifiReconnect::OnGotIp()
{
    return Reported(
        [&]
        {
            if (phase_ != Phase::Attempting)
            {
                return WifiAction{};
            }
            phase_ = Phase::Connected;
            state_ = WifiLinkState::Connected;
            timerToken_ = 0;
            failures_ = 0;
            refusals_ = 0;
            WifiAction action;
            if (!proven_) // the first join: the password works
            {
                proven_ = true;
                action.markProven = true;
            }
            return action;
        });
}

WifiAction WifiReconnect::OnLostIp()
{
    return Reported(
        [&]
        {
            if (phase_ == Phase::Scanning && scanThen_ == ScanThen::StayConnected)
            {
                scanThen_ = ScanThen::Reconnect; // rejoin when the scan ends
                state_ = WifiLinkState::Connecting;
                return WifiAction{};
            }
            if (phase_ != Phase::Connected) // while connecting, ESP-IDF's late notice of an earlier drop
            {
                return WifiAction{};
            }
            failures_ = 1; // a lapsed lease: rejoin through the normal retries, starting at 1 s
            return BeginDisconnect(AfterDisconnect::RetryWait);
        });
}

WifiAction WifiReconnect::OnTimer(uint32_t token)
{
    return Reported(
        [&]
        {
            if (token == 0 || token != timerToken_)
            {
                return WifiAction{};
            }
            timerToken_ = 0;
            switch (phase_)
            {
            case Phase::Waiting:
                return BeginConnect();
            case Phase::Attempting: // the attempt limit: abandon the attempt, counted as a failure
                if (failures_ < UINT8_MAX)
                {
                    ++failures_;
                }
                return BeginDisconnect(AfterDisconnect::RetryWait);
            case Phase::Disconnecting: // the guard: carry on as if our disconnect's event had come
                return Disconnected();
            case Phase::Scanning: // the guard: carry on as if the scan were done
                return ScanDone();
            default:
                return WifiAction{};
            }
        });
}

WifiAction WifiReconnect::OnConnectCallFailed()
{
    return Reported([&] { return phase_ == Phase::Attempting ? Failed() : WifiAction{}; });
}

WifiAction WifiReconnect::OnDisconnectCallFailed()
{
    return Reported([&] { return phase_ == Phase::Disconnecting ? Disconnected() : WifiAction{}; });
}

WifiLinkState WifiReconnect::State() const
{
    return state_;
}
