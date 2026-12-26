#pragma once

#include <string>

namespace fl2d::core {

bool load(const char* utf8_path, std::string& err);
void unload();
bool is_loaded();

} // namespace fl2d::core
