#include "error_state.hpp"

#include <cstddef>

namespace fl2d {

namespace {
constexpr size_t kMaxErrorBytes = 4095;
thread_local std::string g_last_error;

size_t utf8_safe_prefix_len(std::string_view message, size_t max_bytes) {
    if (message.size() <= max_bytes) {
        return message.size();
    }
    size_t len = max_bytes;
    while (len > 0 && (static_cast<unsigned char>(message[len]) & 0xC0u) == 0x80u) {
        --len;
    }
    if (len > 0) {
        const unsigned char lead = static_cast<unsigned char>(message[len]);
        size_t expected = 1;
        if ((lead & 0xE0u) == 0xC0u) expected = 2;
        else if ((lead & 0xF0u) == 0xE0u) expected = 3;
        else if ((lead & 0xF8u) == 0xF0u) expected = 4;
        if (len + expected > max_bytes) {
            return len;
        }
    }
    return max_bytes;
}
}

void set_last_error(std::string_view message) {
    const size_t safe_len = utf8_safe_prefix_len(message, kMaxErrorBytes);
    g_last_error.assign(message.data(), safe_len);
}

void clear_last_error() {
    g_last_error.clear();
}

const char* get_last_error() {
    return g_last_error.c_str();
}

} // namespace fl2d
