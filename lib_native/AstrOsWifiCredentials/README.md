# AstrOsWifiCredentials

The `CONNECT` message's payload (T-010), PURE: standard C++ only (`lib_native/README.md`).

- **Format:** the SSID, a NUL, the password, a NUL, in one `malloc`'d buffer. Neither string can hold a NUL, so every other character survives, `:` included. (Before T-010 the payload was `"ssid:password"`, split on the first `:`, which cut any SSID or password containing one.)
- **`char *packCredentials(const std::string &ssid, const std::string &password)`:** builds the buffer, or returns `nullptr` if `malloc` fails. The caller owns it and hands it on as the message's payload: the producer frees it if the send fails, the consumer after handling (CLAUDE.md, queue message ownership).
- **`void unpackCredentials(const char *packed, std::string &ssid, std::string &password)`:** reads the buffer, cutting the SSID to 32 bytes (`kMaxSsidLength`) and the password to 64 (`kMaxPasswordLength`), what `svc_config_t` and `wifi_config_t` hold. The password is read after the whole SSID, however long. `packed` must come from `packCredentials`.

**Who uses it:** `onWifiConnect` packs (a Connect press); `wifiTask`'s `CONNECT` case unpacks, saves the credentials, and hands them to the controller. Boot doesn't use it: it calls the controller directly.

**Tests:** suite `WifiCredentials` in `test/test_native/wifi_credentials_tests.cpp`.
