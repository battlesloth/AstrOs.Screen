#include <gtest/gtest.h>

#include <cstdlib>
#include <cstring>
#include <string>

#include <wifi_credentials.hpp>

namespace
{
    struct Credentials
    {
        std::string ssid;
        std::string password;
    };

    // Packs, unpacks and frees, as onWifiConnect and wifiTask do between them.
    Credentials PackThenUnpack(const std::string &ssid, const std::string &password)
    {
        Credentials out;
        char *packed = packCredentials(ssid, password);
        EXPECT_NE(packed, nullptr);
        if (packed != nullptr)
        {
            unpackCredentials(packed, out.ssid, out.password);
            free(packed);
        }
        return out;
    }
} // namespace

TEST(WifiCredentials, RoundTrip)
{
    char *packed = packCredentials("Droid", "r2d2");
    ASSERT_NE(packed, nullptr);
    EXPECT_EQ(memcmp(packed, "Droid\0r2d2\0", 11), 0); // the Contract's layout: SSID, NUL, password, NUL
    free(packed);

    Credentials out = PackThenUnpack("Droid", "r2d2");
    EXPECT_EQ(out.ssid, "Droid");
    EXPECT_EQ(out.password, "r2d2");
}

TEST(WifiCredentials, ColonsSurvive) // "ssid:password" split on ':' cut both
{
    Credentials out = PackThenUnpack("my:net", "pa:ss:word");
    EXPECT_EQ(out.ssid, "my:net");
    EXPECT_EQ(out.password, "pa:ss:word");
}

TEST(WifiCredentials, EmptyPassword)
{
    Credentials out = PackThenUnpack("Open", "");
    EXPECT_EQ(out.ssid, "Open");
    EXPECT_EQ(out.password, "");
}

TEST(WifiCredentials, SsidTruncatedTo32)
{
    const std::string ssid = "abcdefghijklmnopqrstuvwxyz0123456789ABCD"; // 40 characters
    Credentials out = PackThenUnpack(ssid, "r2d2");
    EXPECT_EQ(out.ssid, ssid.substr(0, 32));
    EXPECT_EQ(out.password, "r2d2"); // read after the whole SSID, not after its first 32
}

TEST(WifiCredentials, PasswordTruncatedTo64)
{
    std::string password;
    for (int i = 0; i < 70; i++)
    {
        password += static_cast<char>('a' + i % 26);
    }
    Credentials out = PackThenUnpack("Droid", password);
    EXPECT_EQ(out.ssid, "Droid");
    EXPECT_EQ(out.password, password.substr(0, 64));
}
