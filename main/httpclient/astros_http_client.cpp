#include "astros_http_client.hpp"
#include <esp_log.h>
#include <sys/param.h>
#include "../messaging/astros_messaging.hpp"
#include "cJSON.h"
#include <esp_netif.h>
#include "../wifi_controller/wifi_controller.hpp"

#define MAX_HTTP_RECV_BUFFER 512
#define MAX_HTTP_OUTPUT_BUFFER 2048
#define PANIC_STATE_MAX_BODY 64
#define PANIC_STATE_TIMEOUT_MS 2000

static const char *TAG = "AstrOsHttpClient";

esp_err_t httpSyncHandler(esp_http_client_event_t *evt);
esp_err_t httpLogHandler(esp_http_client_event_t *evt);
void sendToUiQueue(AstrOsUiMessageType type, char *message);
static RequestOutcome classifyHttpError(esp_err_t err);
static void postResult(RequestKind kind, RequestOutcome outcome, int status, const std::string &destination);

QueueHandle_t AstrOsHttpClient::queue;

AstrOsHttpClient httpClient;

AstrOsHttpClient::AstrOsHttpClient() {}

AstrOsHttpClient::~AstrOsHttpClient() {}

void AstrOsHttpClient::Init(QueueHandle_t queue, char *apiKey)
{
    this->apiKey = std::string(apiKey);
    AstrOsHttpClient::queue = queue;
}

void AstrOsHttpClient::SetApiKey(const char *apiKey)
{

    ESP_LOGI(TAG, "Setting API Key: '%s', (length: %d)", apiKey, strlen(apiKey));

    this->apiKey = std::string(apiKey);
    ESP_LOGI(TAG, "API Key set to: '%s'", this->apiKey.c_str());
}

void AstrOsHttpClient::SetHost(const char *host)
{
    this->host = std::string(host);
    ESP_LOGI(TAG, "Host set to: %s", this->host.c_str());
}

void AstrOsHttpClient::SetUseHost(bool useHost)
{
    this->useHost = useHost;
    ESP_LOGI(TAG, "Use Host set to: %s", this->useHost ? "true" : "false");
}

void AstrOsHttpClient::SendSyncRequest()
{
    // Debug API key at the start of the function
    ESP_LOGI(TAG, "SendSyncRequest start - API key: '%s' (length: %d)", this->apiKey.c_str(), this->apiKey.length());

    char response_buffer[MAX_HTTP_OUTPUT_BUFFER + 1] = {0};

    // Outlives esp_http_client_init, which copies it; a temporary's c_str() would dangle.
    std::string destination = getDestination();

    esp_http_client_config_t config = {
        .host = destination.c_str(),
        .path = "/api/remotecontrolsync",
        .timeout_ms = 10 * 1000,
        .disable_auto_redirect = true,
        .event_handler = httpSyncHandler,
        .user_data = response_buffer,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL)
    {
        ESP_LOGE(TAG, "Failed to create the sync request");
        postResult(RequestKind::Sync, RequestOutcome::OtherError, 0, destination);
        return;
    }

    esp_http_client_set_method(client, HTTP_METHOD_GET);
    esp_http_client_set_header(client, "x-token", this->apiKey.c_str());

    esp_err_t err = esp_http_client_perform(client);
    int status = esp_http_client_get_status_code(client);
    // perform() returns ESP_OK when a body stops short of its Content-Length (a timeout or a close mid-body). A 2xx cut
    // off like that is a sync that didn't finish answering, so it isn't saved. A body with no declared length can't be
    // checked.
    int64_t contentLength = esp_http_client_get_content_length(client);
    bool cutOff = err == ESP_OK && status >= 200 && status <= 299 && contentLength >= 0 &&
                  !esp_http_client_is_complete_data_received(client);
    esp_http_client_cleanup(client);

    RequestOutcome outcome = cutOff ? RequestOutcome::NoReply : classifyHttpError(err);
    if (cutOff)
    {
        ESP_LOGW(TAG, "Sync body cut off before its Content-Length (%lld)", contentLength);
    }
    ESP_LOGI(TAG, "Sync request ended: %s, status %d", esp_err_to_name(err), status);

    // A failed sync (a 401's "Unauthorized", a 500) leaves scripts.json and the buttons as they were.
    if (shouldSaveSync(outcome, status) && strnlen(response_buffer, MAX_HTTP_OUTPUT_BUFFER) > 0)
    {
        ESP_LOGI(TAG, "Received data: %s", response_buffer);
        sendToUiQueue(AstrOsUiMessageType::SCRIPTS_RECEIVED, response_buffer);
    }

    postResult(RequestKind::Sync, outcome, status, destination);
}

void AstrOsHttpClient::SendScriptCommand(std::string scriptId)
{
    auto query = "id=" + scriptId;
    std::string destination = getDestination();

    esp_http_client_config_t config = {
        .host = destination.c_str(),
        .path = "/api/remotecontrol",
        .query = query.c_str(),
        .disable_auto_redirect = true,
        .event_handler = httpLogHandler,
        .transport_type = HTTP_TRANSPORT_OVER_TCP,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL)
    {
        ESP_LOGE(TAG, "Failed to create the script request");
        postResult(RequestKind::Script, RequestOutcome::OtherError, 0, destination);
        return;
    }

    esp_http_client_set_method(client, HTTP_METHOD_GET);
    esp_http_client_set_header(client, "x-token", this->apiKey.c_str());

    esp_err_t err = esp_http_client_perform(client);
    int status = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);

    postResult(RequestKind::Script, classifyHttpError(err), status, destination);
}

void AstrOsHttpClient::SendPanicStop()
{
    this->sendPanicPost("/api/panicStop", RequestKind::PanicStop);
}

void AstrOsHttpClient::SendPanicClear()
{
    this->sendPanicPost("/api/panicClear", RequestKind::ClearPanic);
}

// A bodiless POST to a panic route.
void AstrOsHttpClient::sendPanicPost(const char *path, RequestKind kind)
{
    std::string destination = this->getDestination();

    esp_http_client_config_t config = {
        .host = destination.c_str(),
        .path = path,
        .disable_auto_redirect = true,
        .event_handler = httpLogHandler,
        .transport_type = HTTP_TRANSPORT_OVER_TCP,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL)
    {
        ESP_LOGE(TAG, "Failed to create the %s request", path);
        postResult(kind, RequestOutcome::OtherError, 0, destination);
        return;
    }

    esp_http_client_set_method(client, HTTP_METHOD_POST);
    esp_http_client_set_header(client, "x-token", this->apiKey.c_str());

    esp_err_t err = esp_http_client_perform(client);
    int status = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);

    postResult(kind, classifyHttpError(err), status, destination);
}

void AstrOsHttpClient::CheckPanicState()
{
    std::string destination = this->getDestination();

    esp_http_client_config_t config = {
        .host = destination.c_str(),
        .path = "/api/panicState",
        .timeout_ms = PANIC_STATE_TIMEOUT_MS,
        .disable_auto_redirect = true,
        .transport_type = HTTP_TRANSPORT_OVER_TCP,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL)
    {
        ESP_LOGW(TAG, "Panic state check failed: couldn't create the request");
        return;
    }

    esp_http_client_set_header(client, "x-token", this->apiKey.c_str());

    char body[PANIC_STATE_MAX_BODY + 1] = {0};
    int status = 0;
    int len = -1;
    esp_err_t err = esp_http_client_open(client, 0);
    if (err == ESP_OK && esp_http_client_fetch_headers(client) < 0)
    {
        err = ESP_ERR_HTTP_FETCH_HEADER;
    }
    if (err == ESP_OK)
    {
        status = esp_http_client_get_status_code(client);
        len = esp_http_client_read_response(client, body, PANIC_STATE_MAX_BODY);
    }
    esp_http_client_close(client);
    esp_http_client_cleanup(client);

    // Polled every 5 s, so success stays quiet; uiUpdateTask logs a change of state.
    bool inPanicStop = false;
    if (err != ESP_OK)
    {
        ESP_LOGW(TAG, "Panic state check failed: %s", esp_err_to_name(err));
    }
    else if (status != 200)
    {
        ESP_LOGW(TAG, "Panic state check failed: status %d", status);
    }
    else if (len < 0 || !parsePanicState(body, len, &inPanicStop))
    {
        ESP_LOGW(TAG, "Panic state check failed: unreadable response");
    }
    else
    {
        char state[2] = {inPanicStop ? '1' : '0', '\0'};
        sendToUiQueue(AstrOsUiMessageType::PANIC_STATE, state);
    }
}

// Router mode: the configured server IP. Else the gateway of the network joined: the Server is the access point.
std::string AstrOsHttpClient::getDestination()
{
    if (this->useHost)
    {
        return this->host;
    }
    char text[IP4ADDR_STRLEN_MAX];
    esp_ip4_addr_t gateway = {.addr = wifiController.Gateway()};
    return esp_ip4addr_ntoa(&gateway, text, sizeof(text));
}

// Sorts esp_http_client_perform()'s error for resultMessage (ESP-IDF 5.2.2: a blocking client's header timeout is
// EAGAIN, the Server closing before a reply is CONNECTION_CLOSED).
static RequestOutcome classifyHttpError(esp_err_t err)
{
    switch (err)
    {
    case ESP_OK:
        return RequestOutcome::Sent;
    case ESP_ERR_HTTP_CONNECT:
        ESP_LOGW(TAG, "HTTP request failed: %s", esp_err_to_name(err));
        return RequestOutcome::CouldNotConnect;
    case ESP_ERR_HTTP_EAGAIN:
    case ESP_ERR_HTTP_FETCH_HEADER:
    case ESP_ERR_HTTP_CONNECTION_CLOSED:
    case ESP_ERR_HTTP_WRITE_DATA:
        ESP_LOGW(TAG, "HTTP request failed: %s", esp_err_to_name(err));
        return RequestOutcome::NoReply;
    default:
        ESP_LOGE(TAG, "HTTP request failed: %s", esp_err_to_name(err));
        return RequestOutcome::OtherError;
    }
}

// The request's one modal, decided after it ended. The WiFi state is read now, so a failure that came with a drop
// names WiFi rather than the Server.
static void postResult(RequestKind kind, RequestOutcome outcome, int status, const std::string &destination)
{
    std::string message = resultMessage(kind, outcome, status, wifiController.LinkState(), destination);
    sendToUiQueue(AstrOsUiMessageType::MODAL_MESSAGE, message.data());
}

bool parsePanicState(const char *body, int len, bool *inPanicStop)
{
    cJSON *root = cJSON_ParseWithLength(body, len);
    const cJSON *state = cJSON_GetObjectItemCaseSensitive(root, "inPanicStop");
    bool found = cJSON_IsBool(state);
    if (found)
    {
        *inPanicStop = cJSON_IsTrue(state);
    }
    cJSON_Delete(root);
    return found;
}

// =======================================================================
// ========================= HTTP Event Handlers =========================
// =======================================================================

void sendToUiQueue(AstrOsUiMessageType type, char *message)
{
    astros_ui_message_t msg;
    msg.type = type;

    auto len = strlen(message);

    if (len > 0)
    {
        msg.message = (char *)malloc(len + 1);
        memcpy(msg.message, message, len);
        msg.message[len] = '\0';
    }
    else
    {
        msg.message = nullptr;
    }

    if (xQueueSend(AstrOsHttpClient::queue, &msg, pdMS_TO_TICKS(500)) != pdTRUE)
    {
        ESP_LOGE(TAG, "Failed to send message to UI update queue");
        free(msg.message);
    }
}

// Copies the sync's body into user_data (SendSyncRequest's zeroed buffer of MAX_HTTP_OUTPUT_BUFFER + 1 bytes). Posts
// nothing: SendSyncRequest decides after the request.
esp_err_t httpSyncHandler(esp_http_client_event_t *evt)
{
    static int output_len; // bytes copied so far
    switch (evt->event_id)
    {
    case HTTP_EVENT_ON_DATA:
    {
        ESP_LOGD(TAG, "HTTP_EVENT_ON_DATA, len=%d", evt->data_len);
        if (output_len == 0)
        {
            memset(evt->user_data, 0, MAX_HTTP_OUTPUT_BUFFER);
        }
        // A chunked body isn't copied, as before T-011.
        if (!esp_http_client_is_chunked_response(evt->client))
        {
            int copy_len = MIN(evt->data_len, (MAX_HTTP_OUTPUT_BUFFER - output_len));
            if (copy_len)
            {
                memcpy((char *)evt->user_data + output_len, evt->data, copy_len);
            }
            output_len += copy_len;
        }
        break;
    }
    case HTTP_EVENT_ON_FINISH:
        ESP_LOGD(TAG, "HTTP_EVENT_ON_FINISH");
        output_len = 0;
        break;
    case HTTP_EVENT_DISCONNECTED:
        httpLogHandler(evt);
        output_len = 0;
        break;
    default:
        break;
    }
    return ESP_OK;
}

// Logs only. The script and panic requests post their modal after esp_http_client_perform() returns:
// HTTP_EVENT_DISCONNECTED can fire twice for one failed request.
esp_err_t httpLogHandler(esp_http_client_event_t *evt)
{
    if (evt->event_id == HTTP_EVENT_DISCONNECTED)
    {
        char url[256] = {0};
        esp_http_client_get_url(evt->client, url, sizeof(url));
        ESP_LOGI(TAG, "HTTP_EVENT_DISCONNECTED => URL: %s, STATUS: %d", url,
                 esp_http_client_get_status_code(evt->client));
    }
    return ESP_OK;
}
