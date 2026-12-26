#include "error_state.hpp"

namespace fl2d {

namespace {
thread_local std::string g_last_error;
}

void set_last_error(std::string_view message) {
    g_last_error.assign(message.data(), message.size());
}

void clear_last_error() {
    g_last_error.clear();
}

const char* get_last_error() {
    return g_last_error.c_str();
}

} // namespace fl2d
