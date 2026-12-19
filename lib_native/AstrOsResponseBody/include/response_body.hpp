#pragma once

#include <cstddef>
#include <string>

// An HTTP response body, collected piece by piece up to a limit. Past the limit it keeps nothing, so a cut-off body
// can't pass for a whole one.
class ResponseBody
{
public:
    // Reserves the limit at once, so the body never moves as it grows.
    explicit ResponseBody(size_t limit) : limit(limit)
    {
        body.reserve(limit);
    }

    void append(const char *data, int length)
    {
        if (overflowed || length <= 0)
        {
            return;
        }
        if (static_cast<size_t>(length) > limit - body.size())
        {
            overflowed = true;
            body.clear();
            return;
        }
        body.append(data, static_cast<size_t>(length));
    }

    bool tooLarge() const
    {
        return overflowed;
    }

    // "" once tooLarge().
    const std::string &text() const
    {
        return body;
    }

private:
    size_t limit;
    std::string body;
    bool overflowed = false;
};
