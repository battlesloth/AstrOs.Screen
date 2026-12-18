#pragma once

#include <string>

#include <wifi_reconnect.hpp>

// The modal texts for the Screen's HTTP requests, chosen from what happened (README.md; the design's table:
// .docs/specs/20261206-2129-wifi-reconnect-and-failure-messages-design.md § T-011).

enum class RequestKind
{
    Script,
    Sync,
    PanicStop,
    ClearPanic
};

// How esp_http_client_perform() ended, as the caller sorts its esp_err_t.
enum class RequestOutcome
{
    Sent,            // a status came back
    CouldNotConnect, // nothing at that IP, refused, or the connect timed out
    NoReply,         // connected, then no answer: the request may have arrived
    TooLarge,        // a sync's body is over the Screen's limit
    Unreadable,      // a sync's body isn't the JSON the Screen loads
    OtherError
};

// What SendSyncRequest found in a sync's body.
struct SyncBodyState
{
    bool tooLarge;
    bool cutOff; // it stopped short of its Content-Length
    bool readable;
};

// The modal for a press or dequeue refused because WiFi isn't connected; "" when state is Connected.
std::string refusedMessage(RequestKind kind, WifiLinkState state);
// The modal after esp_http_client_perform() returned.
std::string resultMessage(RequestKind kind, RequestOutcome outcome, int status, WifiLinkState stateAfter,
                          const std::string &ip);
// What a sync came to, given its body. Only a 2xx is judged by its body: a 401's "Unauthorized" still names the API
// key.
RequestOutcome syncOutcome(RequestOutcome outcome, int status, const SyncBodyState &body);
// True only for Sent with a 2xx status.
bool shouldSaveSync(RequestOutcome outcome, int status);
// Modal text for a failed panic request: "<action> failed (<status>)", plus a reason for the statuses the Server uses.
std::string panicFailureMessage(const char *action, int status);
