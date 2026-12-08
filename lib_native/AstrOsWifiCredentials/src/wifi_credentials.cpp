#include "wifi_credentials.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>

char *packCredentials(const std::string &ssid, const std::string &password)
{
    char *packed = static_cast<char *>(malloc(ssid.size() + 1 + password.size() + 1));
    if (packed == nullptr)
    {
        return nullptr;
    }
    memcpy(packed, ssid.c_str(), ssid.size() + 1); // with its NUL
    memcpy(packed + ssid.size() + 1, password.c_str(), password.size() + 1);
    return packed;
}

void unpackCredentials(const char *packed, std::string &ssid, std::string &password)
{
    const size_t ssidLength = strlen(packed);
    ssid.assign(packed, std::min(ssidLength, kMaxSsidLength));

    const char *packedPassword = packed + ssidLength + 1; // after the whole SSID, however long
    password.assign(packedPassword, std::min(strlen(packedPassword), kMaxPasswordLength));
}
