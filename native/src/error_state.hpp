#pragma once

#include <string>
#include <string_view>

namespace fl2d {

void set_last_error(std::string_view message);
void clear_last_error();
const char* get_last_error();

} // namespace fl2d
