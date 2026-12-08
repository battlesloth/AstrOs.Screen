#ifndef __WIFICONTROLLER_HPP
#define __WIFICONTROLLER_HPP

// needed for QueueHandle_t, must be in this order
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/timers.h>
#include <esp_event.h>
#include <messaging/astros_messaging.hpp>
#include <wifi_reconnect.hpp>
#include <atomic>
#include <string>

// Owns the WiFi state. After Init, only the controller task (TaskEntry) calls esp_wifi_*. ESP-IDF's events, its one
// timer, Scan() and Connect() reach it through its queue, in order, and it carries out what T-008's rules decide
// (lib_native/AstrOsWifiReconnect/README.md).
class WifiController
{
public:
    // Creates the queue and the timer, registers the event handlers, starts WiFi. The controller task calls onProven
    // after a new password's first join (T-008's markProven), to store wifiProven = 1.
    void Init(QueueHandle_t uiQueue, void (*onProven)());
    static void TaskEntry(void *arg); // the controller task's body; app_main creates the task after Init
    void Scan();                      // posts to the controller's queue and returns at once
    void Connect(const std::string &ssid, const std::string &password, bool proven); // likewise
    WifiLinkState LinkState() const; // safe from any task; stored before the state's uiQueue message is posted
    // The last got IP's gateway (esp_ip4_addr_t.addr), safe from any task. Stored before LinkState(), so a reader that
    // sees Connected sees that join's gateway.
    uint32_t Gateway() const;

private:
    enum class ItemType : uint8_t
    {
        StaConnected,
        StaDisconnected,
        ScanDone,
        GotIp,
        LostIp,
        Timer,
        ScanCommand,
        ConnectCommand
    };

    // One controller queue item: plain data, no heap fields.
    struct Item
    {
        ItemType type;
        uint8_t reason;   // StaDisconnected
        uint32_t gateway; // GotIp: esp_ip4_addr_t.addr
        uint32_t token;   // Timer
        char ssid[33];    // ConnectCommand
        char password[65];
        bool proven;
    };

    static void EventHandler(void *arg, esp_event_base_t base, int32_t id, void *data);
    static void TimerCallback(TimerHandle_t timer);
    static void SetTimerToken(void *timer, uint32_t token);

    void Run();
    void Handle(const Item &item);
    void Carry(WifiAction action);
    void Report(const WifiAction &action);
    void PostState(WifiLinkState state);
    bool CallConnect();
    void StopTimer();
    void StartTimer(uint32_t ms, uint32_t token);
    void PostScanResults();
    void PostToUi(AstrOsUiMessageType type, char *message);
    bool Post(const Item &item);

    QueueHandle_t uiQueue = nullptr;
    void (*onProven)() = nullptr;
    QueueHandle_t queue = nullptr;
    TimerHandle_t timer = nullptr;
    std::atomic<WifiLinkState> linkState{WifiLinkState::Off};
    std::atomic<uint32_t> gateway{0}; // the last got IP's; written by the controller task alone

    // The controller task's alone.
    WifiReconnect rules;
    char ssid[33] = "";
    char password[65] = "";
    bool configPending = false; // a Connect command's credentials, not yet given to esp_wifi_set_config
    uint32_t postedGateway = 0; // the last WIFI_CONNECTED's
    bool scanInFlight = false;  // esp_wifi_scan_start succeeded; neither its scan done nor its guard yet
    uint32_t scanToken = 0;     // that scan's guard
};

extern WifiController wifiController;

#endif //__WIFICONTROLLER_HPP
