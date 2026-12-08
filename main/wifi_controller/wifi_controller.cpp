#include "wifi_controller.hpp"
#include <esp_wifi.h>
#include <esp_netif.h>
#include <esp_log.h>

#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

#define TAG "AstrOs Wifi Controller"

#define CONTROLLER_QUEUE_LENGTH 16
#define MAX_SCAN_RECORDS 20
#define TIMER_COMMAND_WAIT pdMS_TO_TICKS(100)
#define COMMAND_WAIT pdMS_TO_TICKS(100)
#define UI_QUEUE_WAIT pdMS_TO_TICKS(500)

// The rules take ESP-IDF's reason numbers as they come.
static_assert(WifiReason::FourWayHandshakeTimeout == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT);
static_assert(WifiReason::BeaconTimeout == WIFI_REASON_BEACON_TIMEOUT);
static_assert(WifiReason::NoApFound == WIFI_REASON_NO_AP_FOUND);
static_assert(WifiReason::AuthFail == WIFI_REASON_AUTH_FAIL);
static_assert(WifiReason::HandshakeTimeout == WIFI_REASON_HANDSHAKE_TIMEOUT);
static_assert(WifiReason::NoApFoundWithCompatibleSecurity == WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY);
static_assert(WifiReason::NoApFoundInAuthmodeThreshold == WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD);
static_assert(WifiReason::NoApFoundInRssiThreshold == WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD);

static_assert(std::atomic<WifiLinkState>::is_always_lock_free);
static_assert(std::atomic<uint32_t>::is_always_lock_free);

WifiController wifiController;

void WifiController::Init(QueueHandle_t uiQueue, void (*onProven)())
{
    this->uiQueue = uiQueue;
    this->onProven = onProven;
    queue = xQueueCreate(CONTROLLER_QUEUE_LENGTH, sizeof(Item));
    timer = xTimerCreate("wifiTimer", pdMS_TO_TICKS(1000), pdFALSE, nullptr, &TimerCallback);
    ESP_ERROR_CHECK(queue != nullptr && timer != nullptr ? ESP_OK : ESP_ERR_NO_MEM);

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_t *sta_netif = esp_netif_create_default_wifi_sta();
    assert(sta_netif);

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &EventHandler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, &EventHandler, NULL));

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
}

void WifiController::Scan()
{
    Item item = {};
    item.type = ItemType::ScanCommand;
    if (!Post(item))
    {
        PostToUi(AstrOsUiMessageType::WIFI_SCAN_COMPLETED, nullptr); // the spinner stops
    }
}

void WifiController::Connect(const std::string &ssid, const std::string &password, bool proven)
{
    Item item = {};
    item.type = ItemType::ConnectCommand;
    strlcpy(item.ssid, ssid.c_str(), sizeof(item.ssid));
    strlcpy(item.password, password.c_str(), sizeof(item.password));
    item.proven = proven;
    Post(item);
}

WifiLinkState WifiController::LinkState() const
{
    return linkState.load();
}

uint32_t WifiController::Gateway() const
{
    return gateway.load();
}

bool WifiController::Post(const Item &item)
{
    if (xQueueSend(queue, &item, COMMAND_WAIT) != pdTRUE)
    {
        ESP_LOGE(TAG, "Controller queue full: command %d dropped", (int)item.type);
        return false;
    }
    return true;
}

//========== ESP-IDF's event task and the timer service: copy and post, nothing else ==========

void WifiController::EventHandler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    Item item = {};
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_CONNECTED)
    {
        item.type = ItemType::StaConnected;
    }
    else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED)
    {
        item.type = ItemType::StaDisconnected;
        item.reason = ((wifi_event_sta_disconnected_t *)data)->reason;
    }
    else if (base == WIFI_EVENT && id == WIFI_EVENT_SCAN_DONE)
    {
        item.type = ItemType::ScanDone;
    }
    else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP)
    {
        item.type = ItemType::GotIp;
        item.gateway = ((ip_event_got_ip_t *)data)->ip_info.gw.addr;
    }
    else if (base == IP_EVENT && id == IP_EVENT_STA_LOST_IP)
    {
        item.type = ItemType::LostIp;
    }
    else
    {
        return;
    }

    if (xQueueSend(wifiController.queue, &item, 0) != pdTRUE)
    {
        ESP_LOGE(TAG, "Controller queue full: event %d lost", (int)item.type);
    }
}

void WifiController::TimerCallback(TimerHandle_t timer)
{
    Item item = {};
    item.type = ItemType::Timer;
    item.token = (uint32_t)(uintptr_t)pvTimerGetTimerID(timer);
    if (xQueueSend(wifiController.queue, &item, 0) != pdTRUE)
    {
        ESP_LOGE(TAG, "Controller queue full: timer %" PRIu32 " lost", item.token);
    }
}

// Runs on the timer service, queued between StopTimer's stop and StartTimer's restart, so the token changes only
// while the timer can't expire: an expiry the service has yet to process never posts a token it wasn't started with.
void WifiController::SetTimerToken(void *timer, uint32_t token)
{
    vTimerSetTimerID((TimerHandle_t)timer, (void *)(uintptr_t)token);
}

//========== The controller task ==========

void WifiController::TaskEntry(void *arg)
{
    wifiController.Run();
}

void WifiController::Run()
{
    Item item;
    while (true)
    {
        if (xQueueReceive(queue, &item, pdMS_TO_TICKS(1000)) != pdTRUE)
        {
            continue;
        }

        auto highWaterMark = uxTaskGetStackHighWaterMark(NULL);
        if (highWaterMark < 500)
        {
            ESP_LOGW(TAG, "Wifi Controller Task Stack HWM: %d", (int)highWaterMark);
        }

        Handle(item);
    }
}

void WifiController::Handle(const Item &item)
{
    switch (item.type)
    {
    case ItemType::StaConnected:
        ESP_LOGI(TAG, "Associated, waiting for an IP address"); // OnGotIp decides Connected
        break;
    case ItemType::StaDisconnected:
        ESP_LOGI(TAG, "Disconnected, reason %d", item.reason);
        Carry(rules.OnDisconnected(item.reason));
        break;
    case ItemType::GotIp:
    {
        gateway = item.gateway; // before Carry stores the state: Gateway() never lags behind Connected
        char text[IP4ADDR_STRLEN_MAX];
        esp_ip4_addr_t gw = {.addr = item.gateway};
        ESP_LOGI(TAG, "Got IP, gateway %s", esp_ip4addr_ntoa(&gw, text, sizeof(text)));

        WifiAction action = rules.OnGotIp();
        Carry(action);
        if (!action.stateChanged)
        {
            if (rules.State() != WifiLinkState::Connected)
            {
                ESP_LOGW(TAG, "Got IP outside an attempt: ignored");
            }
            else if (gateway != postedGateway) // a DHCP renewal changes no state
            {
                PostState(WifiLinkState::Connected);
            }
        }
        break;
    }
    case ItemType::LostIp:
        ESP_LOGI(TAG, "Lost IP");
        Carry(rules.OnLostIp());
        break;
    case ItemType::ScanDone:
        if (!scanInFlight)
        {
            ESP_LOGW(TAG, "Scan done after its guard: results dropped");
            esp_wifi_clear_ap_list();
            break;
        }
        scanInFlight = false;
        PostScanResults();
        Carry(rules.OnScanDone());
        break;
    case ItemType::Timer:
        ESP_LOGI(TAG, "Timer %" PRIu32 " fired", item.token);
        if (scanInFlight && item.token == scanToken) // the scan's guard: the rules carry on without its scan done
        {
            ESP_LOGW(TAG, "No scan done after %" PRIu32 " ms: scan stopped", kScanLimitMs);
            esp_wifi_scan_stop();
            scanInFlight = false;
            PostToUi(AstrOsUiMessageType::WIFI_SCAN_COMPLETED, nullptr);
        }
        Carry(rules.OnTimer(item.token));
        break;
    case ItemType::ScanCommand:
        ESP_LOGI(TAG, "Scan requested");
        Carry(rules.ScanRequested());
        break;
    case ItemType::ConnectCommand:
        memcpy(ssid, item.ssid, sizeof(ssid));
        memcpy(password, item.password, sizeof(password));
        configPending = true;
        ESP_LOGI(TAG, "Connect to %s, pwd_len:%d", ssid, (int)strlen(password));
        Carry(rules.Start(item.proven));
        break;
    }
}

// T-008's carry-out rules: report the flags; before any step but None, stop the timer; make the step's call, then
// start the timer; a call that fails feeds its rule, and the action that comes back is carried out the same way.
void WifiController::Carry(WifiAction action)
{
    while (true)
    {
        Report(action);
        if (action.step == WifiStep::None)
        {
            return;
        }

        StopTimer();
        switch (action.step)
        {
        case WifiStep::Connect:
            if (!CallConnect())
            {
                action = rules.OnConnectCallFailed(); // no event will come
                continue;
            }
            break;
        case WifiStep::Disconnect:
        {
            esp_err_t err = esp_wifi_disconnect();
            ESP_LOGI(TAG, "Disconnecting: %s", esp_err_to_name(err));
            if (err != ESP_OK)
            {
                action = rules.OnDisconnectCallFailed(); // nothing to disconnect: no event will come
                continue;
            }
            break;
        }
        case WifiStep::Scan:
        {
            esp_err_t err = esp_wifi_scan_start(NULL, false);
            if (err != ESP_OK)
            {
                ESP_LOGW(TAG, "Scan failed to start: %s", esp_err_to_name(err));
                PostToUi(AstrOsUiMessageType::WIFI_SCAN_COMPLETED, nullptr); // the spinner stops
                action = rules.OnScanDone();
                continue;
            }
            ESP_LOGI(TAG, "Scanning");
            scanInFlight = true;
            scanToken = action.timerToken;
            break;
        }
        default: // Wait
            ESP_LOGI(TAG, "Retrying in %" PRIu32 " ms", action.timerMs);
            break;
        }

        StartTimer(action.timerMs, action.timerToken);
        return;
    }
}

// The flags on any action: the state first (the button's color), then markProven (store wifiProven = 1), then
// passwordRefused (the modal).
void WifiController::Report(const WifiAction &action)
{
    if (action.stateChanged)
    {
        WifiLinkState state = rules.State();
        linkState = state; // before the message: LinkState() never lags behind the button's color
        PostState(state);
    }
    if (action.markProven && onProven != nullptr) // these credentials' first join
    {
        onProven();
    }
    if (action.passwordRefused) // an unproven password refused twice: stopped, and the state went Off above
    {
        ESP_LOGW(TAG, "Password for %s refused twice: stopped", ssid);
        std::string text = std::string("Couldn't join ") + ssid + ": check the password";
        char *message = strdup(text.c_str());
        if (message == nullptr)
        {
            ESP_LOGE(TAG, "No memory for the password message");
            return;
        }
        PostToUi(AstrOsUiMessageType::MODAL_MESSAGE, message);
    }
}

void WifiController::PostState(WifiLinkState state)
{
    switch (state)
    {
    case WifiLinkState::Connected:
    {
        char text[IP4ADDR_STRLEN_MAX];
        esp_ip4_addr_t gw = {.addr = gateway.load()};
        char *message = strdup(esp_ip4addr_ntoa(&gw, text, sizeof(text)));
        if (message == nullptr)
        {
            ESP_LOGE(TAG, "No memory for the gateway: WIFI_CONNECTED not sent");
            return;
        }
        ESP_LOGI(TAG, "WiFi connected, gateway %s", message);
        postedGateway = gateway;
        PostToUi(AstrOsUiMessageType::WIFI_CONNECTED, message);
        break;
    }
    case WifiLinkState::Connecting:
        ESP_LOGI(TAG, "WiFi connecting");
        PostToUi(AstrOsUiMessageType::WIFI_CONNECTING, nullptr);
        break;
    default:
        ESP_LOGI(TAG, "WiFi off");
        PostToUi(AstrOsUiMessageType::WIFI_DISCONNECTED, nullptr);
        break;
    }
}

// A Connect command's credentials go to ESP-IDF once, right before its first attempt (which can follow a disconnect
// or a scan). Retries reuse them: esp_wifi_set_config writes flash.
bool WifiController::CallConnect()
{
    if (configPending)
    {
        wifi_config_t config;
        memset(&config, 0, sizeof(config));
        config.sta.threshold.authmode = WIFI_AUTH_WPA_PSK;
        memcpy(config.sta.ssid, ssid, strlen(ssid));             // at most 32
        memcpy(config.sta.password, password, strlen(password)); // at most 64
        esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &config);
        if (err != ESP_OK)
        {
            ESP_LOGE(TAG, "Setting the WiFi config failed: %s", esp_err_to_name(err));
            return false; // kept pending for the next attempt
        }
        configPending = false;
    }

    esp_err_t err = esp_wifi_connect();
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Joining %s failed to start: %s", ssid, esp_err_to_name(err));
        return false;
    }
    ESP_LOGI(TAG, "Joining %s", ssid);
    return true;
}

void WifiController::StopTimer()
{
    if (xTimerStop(timer, TIMER_COMMAND_WAIT) != pdPASS)
    {
        ESP_LOGE(TAG, "Timer stop failed");
    }
}

void WifiController::StartTimer(uint32_t ms, uint32_t token)
{
    TickType_t ticks = pdMS_TO_TICKS(ms);
    if (xTimerPendFunctionCall(&SetTimerToken, timer, token, TIMER_COMMAND_WAIT) != pdPASS ||
        xTimerChangePeriod(timer, ticks > 0 ? ticks : 1, TIMER_COMMAND_WAIT) != pdPASS)
    {
        ESP_LOGE(TAG, "Timer start failed: timer %" PRIu32 " (%" PRIu32 " ms) may not fire", token, ms);
    }
}

// After a scan done: one SSID_DETECTED per network the Screen can join (WPA-PSK or better), then WIFI_SCAN_COMPLETED.
void WifiController::PostScanResults()
{
    uint16_t count = 0;
    esp_wifi_scan_get_ap_num(&count);
    if (count > MAX_SCAN_RECORDS)
    {
        count = MAX_SCAN_RECORDS;
    }

    auto records = count > 0 ? (wifi_ap_record_t *)malloc(count * sizeof(wifi_ap_record_t)) : nullptr;
    if (records == nullptr)
    {
        if (count > 0)
        {
            ESP_LOGE(TAG, "No memory for %d scan records", count);
        }
        esp_wifi_clear_ap_list();
        PostToUi(AstrOsUiMessageType::WIFI_SCAN_COMPLETED, nullptr);
        return;
    }

    esp_err_t err = esp_wifi_scan_get_ap_records(&count, records);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Reading the scan failed: %s", esp_err_to_name(err));
        esp_wifi_clear_ap_list();
        count = 0;
    }

    ESP_LOGI(TAG, "Found %d access points", count);
    for (uint16_t i = 0; i < count; i++) // the records actually fetched
    {
        const char *name = (const char *)records[i].ssid;
        ESP_LOGI(TAG, "SSID: %s, Security: %d", name, records[i].authmode);
        if (records[i].authmode < WIFI_AUTH_WPA_PSK)
        {
            ESP_LOGI(TAG, "Skipping network due to security level");
            continue;
        }

        char *message = strndup(name, sizeof(records[i].ssid) - 1);
        if (message != nullptr)
        {
            PostToUi(AstrOsUiMessageType::SSID_DETECTED, message);
        }
    }

    PostToUi(AstrOsUiMessageType::WIFI_SCAN_COMPLETED, nullptr);
    free(records);
}

void WifiController::PostToUi(AstrOsUiMessageType type, char *message)
{
    astros_ui_message_t msg;
    msg.type = type;
    msg.message = message;
    if (xQueueSend(uiQueue, &msg, UI_QUEUE_WAIT) != pdTRUE)
    {
        ESP_LOGE(TAG, "Failed to send message to UI update queue");
        free(message);
    }
}
