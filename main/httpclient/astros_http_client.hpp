#ifndef __HTTP_CLIENT_HPP
#define __HTTP_CLIENT_HPP

#include <esp_err.h>
#include <esp_http_client.h>
#include <string>

class AstrOsHttpClient
{
private:
    std::string apiKey;
    std::string gateway;
    std::string host;
    bool useHost;
    std::string getDestination();
    void sendPanicPost(const char *path, const char *action, const char *sentMessage, const char *failedMessage);

public:
    AstrOsHttpClient();
    ~AstrOsHttpClient();
    void Init(QueueHandle_t queue, char *apiKey);

    static QueueHandle_t queue;

    void SetApiKey(const char *apiKey);
    void SetGateway(const char *host);
    void SetHost(const char *host);
    void SetUseHost(bool useHost);

    void SendSyncRequest();
    void SendScriptCommand(std::string scriptId);
    void SendPanicStop();
    void SendPanicClear();
    // Posts PANIC_STATE ("1" panicked, "0" not); a failure is logged, never shown.
    void CheckPanicState();
};

// Modal text for a failed panic request: "<action> failed (<status>)", plus a reason for the statuses the Server uses.
std::string panicFailureMessage(const char *action, int status);

// Reads {"inPanicStop": <bool>} from body's first len bytes. Returns false, leaving *inPanicStop, if it's absent.
bool parsePanicState(const char *body, int len, bool *inPanicStop);

extern AstrOsHttpClient httpClient;

#endif