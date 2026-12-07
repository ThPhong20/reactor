#pragma once

#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string_view>

namespace app::calibration_console
{

// Tokens borrow the serial line. Queue only parsed values across task boundaries.
struct Arguments {
    std::array<const char*, 4> words{};
    std::size_t count = 0;

    // All supported commands have at most four words. Reject extra arguments.
    bool parse(char* line)
    {
        count = 0;
        char* context = nullptr;
        for (char* word = strtok_r(line, " \t", &context); word; word = strtok_r(nullptr, " \t", &context)) {
            if (count == words.size())
                return false;
            words[count++] = word;
        }
        return true;
    }

    // A missing word compares equal only to an empty string.
    std::string_view operator[](std::size_t index) const { return index < count ? words[index] : ""; }

    // Require a whole numeric token, including a finite result.
    bool number(std::size_t index, float& value) const
    {
        if (index >= count)
            return false;
        char* end = nullptr;
        value = std::strtof(words[index], &end);
        return end != words[index] && *end == '\0' && std::isfinite(value);
    }
};
} // namespace app::calibration_console
