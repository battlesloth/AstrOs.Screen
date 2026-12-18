#include "request_messages.hpp"

namespace
{
    // How a panic message names its request: "Panic Stop NOT sent: …".
    const char *panicName(RequestKind kind)
    {
        return kind == RequestKind::ClearPanic ? "Clear Panic" : "Panic Stop";
    }

    bool isPanic(RequestKind kind)
    {
        return kind == RequestKind::PanicStop || kind == RequestKind::ClearPanic;
    }

    // "The Server …" becomes "the Server …", to follow a prefix.
    std::string lowerFirst(std::string text)
    {
        if (!text.empty() && text[0] >= 'A' && text[0] <= 'Z')
        {
            text[0] = static_cast<char>(text[0] - 'A' + 'a');
        }
        return text;
    }

    const char *successText(RequestKind kind)
    {
        switch (kind)
        {
        case RequestKind::Script:
            return "Script sent";
        case RequestKind::Sync:
            return "Sync Complete";
        case RequestKind::PanicStop:
            return "Panic stop sent";
        case RequestKind::ClearPanic:
            break;
        }
        return "Panic cleared";
    }

    // OtherError's: each request's text from before T-011 (the caller logs the error's name).
    const char *fallbackText(RequestKind kind)
    {
        switch (kind)
        {
        case RequestKind::Script:
            return "Failed to send script command";
        case RequestKind::Sync:
            return "Failed to send sync request";
        case RequestKind::PanicStop:
            return "Failed to send panic stop command";
        case RequestKind::ClearPanic:
            break;
        }
        return "Failed to send clear panic command";
    }

    // A status outside 200-299. The panic requests keep panicFailureMessage's texts (T-005, T-006).
    std::string statusMessage(RequestKind kind, int status)
    {
        if (kind == RequestKind::PanicStop)
        {
            return panicFailureMessage("Panic stop", status);
        }
        if (kind == RequestKind::ClearPanic)
        {
            return panicFailureMessage("Clear panic", status);
        }
        std::string text = status == 401 ? "The Server refused the API key (401). Check it on the Server's Utility page"
                                         : "Server error " + std::to_string(status);
        return kind == RequestKind::Sync ? "Sync failed: " + lowerFirst(text) : text;
    }

    // A transport failure with WiFi still up: the Server's fault, or the IP's. With no reply, it may have arrived.
    std::string serverMessage(RequestKind kind, bool noReply, const std::string &ip)
    {
        std::string text = noReply ? "The Server at " + ip + " didn't answer" : "Can't reach the Server at " + ip;
        switch (kind)
        {
        case RequestKind::Script:
            return text;
        case RequestKind::Sync:
            return "Sync failed: " + lowerFirst(text);
        case RequestKind::PanicStop:
        case RequestKind::ClearPanic:
            break;
        }
        return std::string(panicName(kind)) + (noReply ? " may not have arrived: " : " NOT sent: ") + lowerFirst(text);
    }

    // A transport failure after WiFi left Connected: name WiFi, not the Server.
    std::string wifiDroppedMessage(RequestKind kind, bool noReply)
    {
        switch (kind)
        {
        case RequestKind::Script:
            return noReply ? "WiFi dropped: the script may not have arrived" : "Script NOT sent: WiFi dropped";
        case RequestKind::Sync:
            return "Sync failed: WiFi dropped"; // a sync carries no command, so "may not have arrived" says nothing
        case RequestKind::PanicStop:
        case RequestKind::ClearPanic:
            break;
        }
        std::string name = panicName(kind);
        return noReply ? "WiFi dropped: " + name + " may not have arrived" : name + " NOT sent: WiFi dropped";
    }

    // Redirects are disabled, so anything outside 200-299 (a 3xx too) is a failure.
    bool is2xx(int status)
    {
        return status >= 200 && status <= 299;
    }
} // namespace

std::string refusedMessage(RequestKind kind, WifiLinkState state)
{
    if (state == WifiLinkState::Connected)
    {
        return "";
    }
    bool reconnecting = state == WifiLinkState::Connecting;
    if (isPanic(kind))
    {
        return std::string(panicName(kind)) +
               (reconnecting ? " NOT sent: WiFi is reconnecting" : " NOT sent: not connected to WiFi");
    }
    return reconnecting ? "WiFi is reconnecting. Try again in a moment" : "Not connected to WiFi";
}

std::string resultMessage(RequestKind kind, RequestOutcome outcome, int status, WifiLinkState stateAfter,
                          const std::string &ip)
{
    switch (outcome)
    {
    case RequestOutcome::Sent:
        return is2xx(status) ? successText(kind) : statusMessage(kind, status);
    case RequestOutcome::CouldNotConnect:
    case RequestOutcome::NoReply:
    {
        bool noReply = outcome == RequestOutcome::NoReply;
        return stateAfter == WifiLinkState::Connected ? serverMessage(kind, noReply, ip)
                                                      : wifiDroppedMessage(kind, noReply);
    }
    case RequestOutcome::TooLarge:
        return kind == RequestKind::Sync ? "Sync failed: too many button pages for the Screen" : fallbackText(kind);
    case RequestOutcome::Unreadable:
        return kind == RequestKind::Sync ? "Sync failed: couldn't read the Server's reply" : fallbackText(kind);
    case RequestOutcome::OtherError:
        break;
    }
    return fallbackText(kind);
}

RequestOutcome syncOutcome(RequestOutcome outcome, int status, const SyncBodyState &body)
{
    if (outcome != RequestOutcome::Sent || !is2xx(status))
    {
        return outcome;
    }
    if (body.tooLarge)
    {
        return RequestOutcome::TooLarge;
    }
    if (body.cutOff)
    {
        return RequestOutcome::NoReply;
    }
    return body.readable ? RequestOutcome::Sent : RequestOutcome::Unreadable;
}

bool shouldSaveSync(RequestOutcome outcome, int status)
{
    return outcome == RequestOutcome::Sent && is2xx(status);
}

std::string panicFailureMessage(const char *action, int status)
{
    std::string message = std::string(action) + " failed (" + std::to_string(status) + ")";

    switch (status)
    {
    case 401:
        return message + ": check the API key, or update AstrOs.Server";
    case 404:
        return message + ": update AstrOs.Server";
    case 423:
        return message + ": a firmware flash is running";
    case 500:
        return message + ": the Server hit an internal error";
    case 503:
        return message + ": check the Server (serial link or database)";
    default:
        return message;
    }
}
