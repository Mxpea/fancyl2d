#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace fl2d {

std::filesystem::path path_from_utf8(std::string_view utf8);

bool resolve_contained_file(
    const std::filesystem::path& root_canonical,
    std::string_view relative,
    const std::vector<std::string_view>& allowed_exts,
    std::filesystem::path& out_path,
    std::string& err);

bool read_file_bytes(
    const std::filesystem::path& path,
    size_t max_bytes,
    std::vector<uint8_t>& out,
    std::string& err);

std::vector<uint8_t> normalize_json_for_cubism(const std::vector<uint8_t>& input);

bool read_cubism_json_bytes(
    const std::filesystem::path& path,
    size_t max_bytes,
    std::vector<uint8_t>& out,
    std::string& err);

} // namespace fl2d
