#include <gtest/gtest.h>

#include <string>

#include <response_body.hpp>

namespace
{
    // Appends text in pieces of at most `piece` bytes, as esp_http_client hands over a body.
    void appendInPieces(ResponseBody &body, const std::string &text, size_t piece)
    {
        for (size_t at = 0; at < text.size(); at += piece)
        {
            std::string part = text.substr(at, piece);
            body.append(part.data(), static_cast<int>(part.size()));
        }
    }

    // A body of `size` bytes whose every position is recognizable.
    std::string pattern(size_t size)
    {
        std::string text;
        for (size_t i = 0; i < size; i++)
        {
            text.push_back(static_cast<char>('a' + i % 26));
        }
        return text;
    }
} // namespace

TEST(ResponseBody, StartsEmpty)
{
    ResponseBody body(100);
    EXPECT_EQ(body.text(), "");
    EXPECT_FALSE(body.tooLarge());
}

// The sync that broke v1.0.0: over 2,048 bytes, in 512-byte pieces.
TEST(ResponseBody, KeepsABodyInPieces)
{
    std::string sync = pattern(2600);
    ResponseBody body(32 * 1024);
    appendInPieces(body, sync, 512);
    EXPECT_EQ(body.text(), sync);
    EXPECT_FALSE(body.tooLarge());
}

TEST(ResponseBody, KeepsABodyOfExactlyTheLimit)
{
    std::string text = pattern(1000);
    ResponseBody body(1000);
    appendInPieces(body, text, 512);
    EXPECT_EQ(body.text(), text);
    EXPECT_FALSE(body.tooLarge());
}

TEST(ResponseBody, OneByteOverTheLimitKeepsNothing)
{
    ResponseBody body(1000);
    appendInPieces(body, pattern(1001), 512);
    EXPECT_TRUE(body.tooLarge());
    EXPECT_EQ(body.text(), "");
}

// A later piece that would fit on its own mustn't start a new body.
TEST(ResponseBody, StaysTooLarge)
{
    ResponseBody body(1000);
    appendInPieces(body, pattern(1001), 512);
    body.append("{}", 2);
    EXPECT_TRUE(body.tooLarge());
    EXPECT_EQ(body.text(), "");
}

TEST(ResponseBody, IgnoresAnEmptyPiece)
{
    ResponseBody body(4);
    body.append("ab", 2);
    body.append(nullptr, 0);
    body.append("cd", -1);
    EXPECT_EQ(body.text(), "ab");
    EXPECT_FALSE(body.tooLarge());
}
