#include <gtest/gtest.h>

#include <string>

#include <request_messages.hpp>

// Every row of the design's T-011 table (.docs/specs/20261206-2129-wifi-reconnect-and-failure-messages-design.md),
// texts exactly as .docs/tasks/T-011-failure-messages.md pins them.

namespace
{
    const std::string ip = "192.168.4.1";

    std::string result(RequestKind kind, RequestOutcome outcome, int status = 0,
                       WifiLinkState stateAfter = WifiLinkState::Connected)
    {
        return resultMessage(kind, outcome, status, stateAfter, ip);
    }
} // namespace

TEST(RequestMessages, RefusedWhileConnecting)
{
    EXPECT_EQ(refusedMessage(RequestKind::Script, WifiLinkState::Connecting),
              "WiFi is reconnecting. Try again in a moment");
    EXPECT_EQ(refusedMessage(RequestKind::Sync, WifiLinkState::Connecting),
              "WiFi is reconnecting. Try again in a moment");
    EXPECT_EQ(refusedMessage(RequestKind::PanicStop, WifiLinkState::Connecting),
              "Panic Stop NOT sent: WiFi is reconnecting");
    EXPECT_EQ(refusedMessage(RequestKind::ClearPanic, WifiLinkState::Connecting),
              "Clear Panic NOT sent: WiFi is reconnecting");
}

TEST(RequestMessages, RefusedWhileOff)
{
    EXPECT_EQ(refusedMessage(RequestKind::Script, WifiLinkState::Off), "Not connected to WiFi");
    EXPECT_EQ(refusedMessage(RequestKind::Sync, WifiLinkState::Off), "Not connected to WiFi");
    EXPECT_EQ(refusedMessage(RequestKind::PanicStop, WifiLinkState::Off), "Panic Stop NOT sent: not connected to WiFi");
    EXPECT_EQ(refusedMessage(RequestKind::ClearPanic, WifiLinkState::Off),
              "Clear Panic NOT sent: not connected to WiFi");
}

TEST(RequestMessages, NotRefusedWhileConnected)
{
    EXPECT_EQ(refusedMessage(RequestKind::Script, WifiLinkState::Connected), "");
    EXPECT_EQ(refusedMessage(RequestKind::Sync, WifiLinkState::Connected), "");
    EXPECT_EQ(refusedMessage(RequestKind::PanicStop, WifiLinkState::Connected), "");
    EXPECT_EQ(refusedMessage(RequestKind::ClearPanic, WifiLinkState::Connected), "");
}

TEST(RequestMessages, SuccessTexts)
{
    EXPECT_EQ(result(RequestKind::Script, RequestOutcome::Sent, 200), "Script sent");
    EXPECT_EQ(result(RequestKind::Sync, RequestOutcome::Sent, 200), "Sync Complete");
    EXPECT_EQ(result(RequestKind::PanicStop, RequestOutcome::Sent, 200), "Panic stop sent");
    EXPECT_EQ(result(RequestKind::ClearPanic, RequestOutcome::Sent, 200), "Panic cleared");
    // 2xx is 200-299, whatever WiFi did after the reply.
    EXPECT_EQ(result(RequestKind::Script, RequestOutcome::Sent, 299), "Script sent");
    EXPECT_EQ(result(RequestKind::Script, RequestOutcome::Sent, 204, WifiLinkState::Connecting), "Script sent");
}

TEST(RequestMessages, ApiKeyRefused)
{
    EXPECT_EQ(result(RequestKind::Script, RequestOutcome::Sent, 401),
              "The Server refused the API key (401). Check it on the Server's Utility page");
    EXPECT_EQ(result(RequestKind::Sync, RequestOutcome::Sent, 401),
              "Sync failed: the Server refused the API key (401). Check it on the Server's Utility page");
    EXPECT_EQ(result(RequestKind::PanicStop, RequestOutcome::Sent, 401), panicFailureMessage("Panic stop", 401));
    EXPECT_EQ(result(RequestKind::ClearPanic, RequestOutcome::Sent, 401), panicFailureMessage("Clear panic", 401));
}

TEST(RequestMessages, ServerError)
{
    EXPECT_EQ(result(RequestKind::Script, RequestOutcome::Sent, 500), "Server error 500");
    EXPECT_EQ(result(RequestKind::Sync, RequestOutcome::Sent, 500), "Sync failed: server error 500");
    // Non-2xx is anything outside 200-299: redirects are disabled, so a 3xx is an error too.
    EXPECT_EQ(result(RequestKind::Script, RequestOutcome::Sent, 302), "Server error 302");
    EXPECT_EQ(result(RequestKind::Script, RequestOutcome::Sent, 199), "Server error 199");
    EXPECT_EQ(result(RequestKind::Sync, RequestOutcome::Sent, 300), "Sync failed: server error 300");
    EXPECT_EQ(result(RequestKind::PanicStop, RequestOutcome::Sent, 503), panicFailureMessage("Panic stop", 503));
    EXPECT_EQ(result(RequestKind::ClearPanic, RequestOutcome::Sent, 404), panicFailureMessage("Clear panic", 404));
}

TEST(RequestMessages, CantReach)
{
    EXPECT_EQ(result(RequestKind::Script, RequestOutcome::CouldNotConnect), "Can't reach the Server at 192.168.4.1");
    EXPECT_EQ(result(RequestKind::Sync, RequestOutcome::CouldNotConnect),
              "Sync failed: can't reach the Server at 192.168.4.1");
    EXPECT_EQ(result(RequestKind::PanicStop, RequestOutcome::CouldNotConnect),
              "Panic Stop NOT sent: can't reach the Server at 192.168.4.1");
    EXPECT_EQ(result(RequestKind::ClearPanic, RequestOutcome::CouldNotConnect),
              "Clear Panic NOT sent: can't reach the Server at 192.168.4.1");
}

TEST(RequestMessages, NoReply)
{
    EXPECT_EQ(result(RequestKind::Script, RequestOutcome::NoReply), "The Server at 192.168.4.1 didn't answer");
    EXPECT_EQ(result(RequestKind::Sync, RequestOutcome::NoReply),
              "Sync failed: the Server at 192.168.4.1 didn't answer");
    EXPECT_EQ(result(RequestKind::PanicStop, RequestOutcome::NoReply),
              "Panic Stop may not have arrived: the Server at 192.168.4.1 didn't answer");
    EXPECT_EQ(result(RequestKind::ClearPanic, RequestOutcome::NoReply),
              "Clear Panic may not have arrived: the Server at 192.168.4.1 didn't answer");
}

TEST(RequestMessages, WifiDropped)
{
    for (WifiLinkState after : {WifiLinkState::Connecting, WifiLinkState::Off})
    {
        SCOPED_TRACE(after == WifiLinkState::Connecting ? "Connecting" : "Off");
        EXPECT_EQ(result(RequestKind::Script, RequestOutcome::CouldNotConnect, 0, after),
                  "Script NOT sent: WiFi dropped");
        EXPECT_EQ(result(RequestKind::Script, RequestOutcome::NoReply, 0, after),
                  "WiFi dropped: the script may not have arrived");
        EXPECT_EQ(result(RequestKind::Sync, RequestOutcome::CouldNotConnect, 0, after), "Sync failed: WiFi dropped");
        EXPECT_EQ(result(RequestKind::Sync, RequestOutcome::NoReply, 0, after), "Sync failed: WiFi dropped");
        EXPECT_EQ(result(RequestKind::PanicStop, RequestOutcome::CouldNotConnect, 0, after),
                  "Panic Stop NOT sent: WiFi dropped");
        EXPECT_EQ(result(RequestKind::PanicStop, RequestOutcome::NoReply, 0, after),
                  "WiFi dropped: Panic Stop may not have arrived");
        EXPECT_EQ(result(RequestKind::ClearPanic, RequestOutcome::CouldNotConnect, 0, after),
                  "Clear Panic NOT sent: WiFi dropped");
        EXPECT_EQ(result(RequestKind::ClearPanic, RequestOutcome::NoReply, 0, after),
                  "WiFi dropped: Clear Panic may not have arrived");
    }
}

TEST(RequestMessages, OtherErrorFallbacks)
{
    for (WifiLinkState after : {WifiLinkState::Connected, WifiLinkState::Off})
    {
        SCOPED_TRACE(after == WifiLinkState::Connected ? "Connected" : "Off");
        EXPECT_EQ(result(RequestKind::Script, RequestOutcome::OtherError, 0, after), "Failed to send script command");
        EXPECT_EQ(result(RequestKind::Sync, RequestOutcome::OtherError, 0, after), "Failed to send sync request");
        EXPECT_EQ(result(RequestKind::PanicStop, RequestOutcome::OtherError, 0, after),
                  "Failed to send panic stop command");
        EXPECT_EQ(result(RequestKind::ClearPanic, RequestOutcome::OtherError, 0, after),
                  "Failed to send clear panic command");
    }
}

TEST(RequestMessages, SyncSavesOnlyOn2xx)
{
    EXPECT_TRUE(shouldSaveSync(RequestOutcome::Sent, 200));
    EXPECT_TRUE(shouldSaveSync(RequestOutcome::Sent, 299));
    EXPECT_FALSE(shouldSaveSync(RequestOutcome::Sent, 199));
    EXPECT_FALSE(shouldSaveSync(RequestOutcome::Sent, 300));
    EXPECT_FALSE(shouldSaveSync(RequestOutcome::Sent, 401));
    EXPECT_FALSE(shouldSaveSync(RequestOutcome::Sent, 500));
    EXPECT_FALSE(shouldSaveSync(RequestOutcome::CouldNotConnect, 200));
    EXPECT_FALSE(shouldSaveSync(RequestOutcome::NoReply, 200));
    EXPECT_FALSE(shouldSaveSync(RequestOutcome::OtherError, 200));
}

// T-015: a 200 whose body the Screen can't use. The status and WiFi's state after it don't change the text.
TEST(RequestMessages, SyncBodyUnusable)
{
    for (WifiLinkState after : {WifiLinkState::Connected, WifiLinkState::Connecting, WifiLinkState::Off})
    {
        EXPECT_EQ(result(RequestKind::Sync, RequestOutcome::TooLarge, 200, after),
                  "Sync failed: too many button pages for the Screen");
        EXPECT_EQ(result(RequestKind::Sync, RequestOutcome::Unreadable, 200, after),
                  "Sync failed: couldn't read the Server's reply");
    }
    EXPECT_FALSE(shouldSaveSync(RequestOutcome::TooLarge, 200));
    EXPECT_FALSE(shouldSaveSync(RequestOutcome::Unreadable, 200));
}

TEST(RequestMessages, SyncOutcomeJudgesA2xxByItsBody)
{
    const SyncBodyState good = {.tooLarge = false, .cutOff = false, .readable = true};
    const SyncBodyState unreadable = {.tooLarge = false, .cutOff = false, .readable = false};
    const SyncBodyState cutOff = {.tooLarge = false, .cutOff = true, .readable = false};
    const SyncBodyState tooLarge = {.tooLarge = true, .cutOff = false, .readable = false};
    const SyncBodyState tooLargeAndCutOff = {.tooLarge = true, .cutOff = true, .readable = false};

    EXPECT_EQ(syncOutcome(RequestOutcome::Sent, 200, good), RequestOutcome::Sent);
    EXPECT_EQ(syncOutcome(RequestOutcome::Sent, 200, unreadable), RequestOutcome::Unreadable);
    EXPECT_EQ(syncOutcome(RequestOutcome::Sent, 200, cutOff), RequestOutcome::NoReply);
    EXPECT_EQ(syncOutcome(RequestOutcome::Sent, 200, tooLarge), RequestOutcome::TooLarge);
    // Another try wouldn't help, so the size is the cause to name.
    EXPECT_EQ(syncOutcome(RequestOutcome::Sent, 200, tooLargeAndCutOff), RequestOutcome::TooLarge);
}

// JSON that happens to parse isn't a whole body: the length check still counts.
TEST(RequestMessages, SyncOutcomeCutOffBeatsReadable)
{
    const SyncBodyState body = {.tooLarge = false, .cutOff = true, .readable = true};
    EXPECT_EQ(syncOutcome(RequestOutcome::Sent, 200, body), RequestOutcome::NoReply);
}

TEST(RequestMessages, SyncOutcomeKeepsOtherFailures)
{
    const SyncBodyState body = {.tooLarge = false, .cutOff = true, .readable = false};
    EXPECT_EQ(syncOutcome(RequestOutcome::Sent, 401, body), RequestOutcome::Sent);
    EXPECT_EQ(syncOutcome(RequestOutcome::Sent, 500, body), RequestOutcome::Sent);
    EXPECT_EQ(syncOutcome(RequestOutcome::CouldNotConnect, 0, body), RequestOutcome::CouldNotConnect);
    EXPECT_EQ(syncOutcome(RequestOutcome::NoReply, 200, body), RequestOutcome::NoReply);
    EXPECT_EQ(syncOutcome(RequestOutcome::OtherError, 200, body), RequestOutcome::OtherError);
}

// The strings as astros_http_client.cpp had them before the move (T-005, T-006).
TEST(RequestMessages, PanicFailureMessageUnchanged)
{
    EXPECT_EQ(panicFailureMessage("Panic stop", 401),
              "Panic stop failed (401): check the API key, or update AstrOs.Server");
    EXPECT_EQ(panicFailureMessage("Panic stop", 404), "Panic stop failed (404): update AstrOs.Server");
    EXPECT_EQ(panicFailureMessage("Panic stop", 423), "Panic stop failed (423): a firmware flash is running");
    EXPECT_EQ(panicFailureMessage("Panic stop", 500), "Panic stop failed (500): the Server hit an internal error");
    EXPECT_EQ(panicFailureMessage("Clear panic", 503),
              "Clear panic failed (503): check the Server (serial link or database)");
    EXPECT_EQ(panicFailureMessage("Clear panic", 418), "Clear panic failed (418)");
}
