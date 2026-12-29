#include "path_guard.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <system_error>

#ifdef _WIN32
#include <windows.h>
#endif

namespace fl2d {

namespace {

std::string to_lower_ascii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

bool is_whitespace_only(std::string_view s) {
    for (unsigned char c : s) {
        if (!std::isspace(c)) {
            return false;
        }
    }
    return true;
}

bool has_allowed_extension(std::string_view relative, const std::vector<std::string_view>& allowed_exts) {
    const std::string lower = to_lower_ascii(relative);
    for (std::string_view ext : allowed_exts) {
        const std::string lower_ext = to_lower_ascii(ext);
        if (lower.size() >= lower_ext.size() &&
            lower.compare(lower.size() - lower_ext.size(), lower_ext.size(), lower_ext) == 0) {
            return true;
        }
    }
    return false;
}

bool is_path_within_root(const std::filesystem::path& root, const std::filesystem::path& candidate) {
    auto root_it = root.begin();
    auto cand_it = candidate.begin();
    for (; root_it != root.end(); ++root_it, ++cand_it) {
        if (cand_it == candidate.end()) {
            return false;
        }
#ifdef _WIN32
        const std::wstring a = root_it->wstring();
        const std::wstring b = cand_it->wstring();
        if (a.size() != b.size()) {
            return false;
        }
        if (_wcsicmp(a.c_str(), b.c_str()) != 0) {
            return false;
        }
#else
        if (*root_it != *cand_it) {
            return false;
        }
#endif
    }
    return true;
}

} // namespace

std::filesystem::path path_from_utf8(std::string_view utf8) {
#ifdef _WIN32
    if (utf8.empty()) {
        return {};
    }
    const int needed = MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS,
        utf8.data(), static_cast<int>(utf8.size()),
        nullptr, 0);
    if (needed <= 0) {
        return {};
    }
    std::wstring wide(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS,
        utf8.data(), static_cast<int>(utf8.size()),
        wide.data(), needed);
    return std::filesystem::path(wide);
#else
    return std::filesystem::path(std::string(utf8));
#endif
}

bool resolve_contained_file(
    const std::filesystem::path& root_canonical,
    std::string_view relative,
    const std::vector<std::string_view>& allowed_exts,
    std::filesystem::path& out_path,
    std::string& err) {
    out_path.clear();

    if (relative.empty() || is_whitespace_only(relative)) {
        err = "Invalid relative path: empty";
        return false;
    }

    // Reject control chars, drive/ADS colons, leading slash, and leading backslash (root-relative or UNC).
    if (relative.front() == '/' || relative.front() == '\\' ||
        relative.find(':') != std::string_view::npos) {
        err = "Invalid relative path: disallowed character or absolute prefix";
        return false;
    }
    for (unsigned char c : relative) {
        if (c == '\0' || c < 0x20) {
            err = "Invalid relative path: control character";
            return false;
        }
    }

    // Normalize Windows relative backslash separators to forward slashes before checks.
    std::string normalized(relative);
    std::replace(normalized.begin(), normalized.end(), '\\', '/');

    // Reject ".." path segments explicitly.
    size_t start = 0;
    while (start <= normalized.size()) {
        const size_t slash = normalized.find('/', start);
        const size_t end = (slash == std::string::npos) ? normalized.size() : slash;
        const std::string_view seg(normalized.data() + start, end - start);
        if (seg == "..") {
            err = "Invalid relative path: parent traversal";
            return false;
        }
        if (slash == std::string::npos) {
            break;
        }
        start = slash + 1;
    }

    if (!allowed_exts.empty() && !has_allowed_extension(normalized, allowed_exts)) {
        err = "Disallowed file extension";
        return false;
    }

    const std::filesystem::path rel_path = path_from_utf8(normalized);
    if (rel_path.empty() || rel_path.is_absolute() || rel_path.has_root_name() || rel_path.has_root_directory()) {
        err = "Invalid relative path: absolute or malformed UTF-8";
        return false;
    }

    std::error_code ec;
    const std::filesystem::path combined = (root_canonical / rel_path).lexically_normal();
    if (!is_path_within_root(root_canonical, combined)) {
        err = "Path escapes model directory";
        return false;
    }

    const std::filesystem::path real = std::filesystem::canonical(combined, ec);
    if (ec) {
        err = "File not found or inaccessible: " + normalized;
        return false;
    }
    if (!is_path_within_root(root_canonical, real)) {
        err = "Resolved path escapes model directory";
        return false;
    }
    if (!std::filesystem::is_regular_file(real, ec) || ec) {
        err = "Path is not a regular file";
        return false;
    }

    out_path = real;
    return true;
}

bool read_file_bytes(
    const std::filesystem::path& path,
    size_t max_bytes,
    std::vector<uint8_t>& out,
    std::string& err) {
    out.clear();

    std::error_code ec;
    const uintmax_t file_size = std::filesystem::file_size(path, ec);
    if (ec) {
        err = "Failed to query file size";
        return false;
    }
    if (file_size > max_bytes) {
        err = "File exceeds maximum allowed size";
        return false;
    }

    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open()) {
        err = "Failed to open file";
        return false;
    }

    out.resize(static_cast<size_t>(file_size));
    if (file_size > 0) {
        ifs.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(file_size));
        if (!ifs) {
            out.clear();
            err = "Failed to read file contents";
            return false;
        }
    }
    return true;
}

} // namespace fl2d
