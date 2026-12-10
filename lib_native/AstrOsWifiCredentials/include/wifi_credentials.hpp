#ifndef __WIFI_CREDENTIALS_HPP
#define __WIFI_CREDENTIALS_HPP

#include <cstddef>
#include <string>

// The CONNECT message's payload: the SSID, a NUL, the password, a NUL, in one malloc'd buffer. Neither string can hold
// a NUL, so every other character survives, ':' included.

inline constexpr size_t kMaxSsidLength = 32;     // wifi_config_t and svc_config_t hold 32 bytes of SSID
inline constexpr size_t kMaxPasswordLength = 64; // and 64 of password

// malloc'd; the caller owns it, and hands it on as a queue message's payload. nullptr if malloc fails.
char *packCredentials(const std::string &ssid, const std::string &password);

// Reads packCredentials' buffer, cutting the SSID to kMaxSsidLength bytes and the password to kMaxPasswordLength.
void unpackCredentials(const char *packed, std::string &ssid, std::string &password);

#endif
