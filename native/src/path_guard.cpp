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

namespace {

int hex_value(uint8_t c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

bool parse_hex4(const std::vector<uint8_t>& input, size_t pos, uint32_t& out) {
    if (pos + 4 > input.size()) return false;
    uint32_t val = 0;
    for (size_t k = 0; k < 4; ++k) {
        const int h = hex_value(input[pos + k]);
        if (h < 0) return false;
        val = (val << 4) | static_cast<uint32_t>(h);
    }
    out = val;
    return true;
}

void append_json_codepoint(std::vector<uint8_t>& out, uint32_t cp) {
    if (cp == '"') {
        out.push_back('\\');
        out.push_back('"');
    } else if (cp == '\\') {
        out.push_back('\\');
        out.push_back('\\');
    } else if (cp == '\b') {
        out.push_back('\\');
        out.push_back('b');
    } else if (cp == '\f') {
        out.push_back('\\');
        out.push_back('f');
    } else if (cp == '\n') {
        out.push_back('\\');
        out.push_back('n');
    } else if (cp == '\r') {
        out.push_back('\\');
        out.push_back('r');
    } else if (cp == '\t') {
        out.push_back('\\');
        out.push_back('t');
    } else if (cp < 0x20u) {
        out.push_back(' ');
    } else if (cp <= 0x7Fu) {
        out.push_back(static_cast<uint8_t>(cp));
    } else if (cp <= 0x7FFu) {
        out.push_back(static_cast<uint8_t>(0xC0u | (cp >> 6)));
        out.push_back(static_cast<uint8_t>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0xFFFFu) {
        out.push_back(static_cast<uint8_t>(0xE0u | (cp >> 12)));
        out.push_back(static_cast<uint8_t>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<uint8_t>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0x10FFFFu) {
        out.push_back(static_cast<uint8_t>(0xF0u | (cp >> 18)));
        out.push_back(static_cast<uint8_t>(0x80u | ((cp >> 12) & 0x3Fu)));
        out.push_back(static_cast<uint8_t>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<uint8_t>(0x80u | (cp & 0x3Fu)));
    }
}

void append_normalized_number(std::vector<uint8_t>& out, std::string_view num) {
    const bool has_exp = (num.find('e') != std::string_view::npos || num.find('E') != std::string_view::npos);
    if (!has_exp) {
        out.insert(out.end(), num.begin(), num.end());
        return;
    }

    size_t idx = 0;
    bool negative = false;
    if (idx < num.size() && num[idx] == '-') {
        negative = true;
        ++idx;
    }

    std::string digits;
    digits.reserve(num.size());
    bool seen_dot = false;
    int frac_digits = 0;
    while (idx < num.size() && num[idx] != 'e' && num[idx] != 'E') {
        const char ch = num[idx++];
        if (ch == '.') {
            seen_dot = true;
        } else if (ch >= '0' && ch <= '9') {
            digits.push_back(ch);
            if (seen_dot) {
                ++frac_digits;
            }
        }
    }

    int exp = 0;
    if (idx < num.size() && (num[idx] == 'e' || num[idx] == 'E')) {
        ++idx;
        bool exp_neg = false;
        if (idx < num.size() && (num[idx] == '-' || num[idx] == '+')) {
            exp_neg = (num[idx] == '-');
            ++idx;
        }
        while (idx < num.size() && num[idx] >= '0' && num[idx] <= '9') {
            if (exp < 1000) {
                exp = exp * 10 + (num[idx] - '0');
            }
            ++idx;
        }
        if (exp_neg) {
            exp = -exp;
        }
    }

    const size_t first_nonzero = digits.find_first_not_of('0');
    if (first_nonzero == std::string::npos) {
        out.push_back('0');
        return;
    }
    digits.erase(0, first_nonzero);

    const int shift = exp - frac_digits;
    if (shift >= 0) {
        if (negative) out.push_back('-');
        out.insert(out.end(), digits.begin(), digits.end());
        const int zeros = std::min(shift, 64);
        out.insert(out.end(), static_cast<size_t>(zeros), '0');
        return;
    }

    const int int_len = static_cast<int>(digits.size()) + shift;
    if (int_len > 0) {
        std::string frac = digits.substr(static_cast<size_t>(int_len));
        while (!frac.empty() && frac.back() == '0') {
            frac.pop_back();
        }
        if (negative) out.push_back('-');
        out.insert(out.end(), digits.begin(), digits.begin() + int_len);
        if (!frac.empty()) {
            out.push_back('.');
            out.insert(out.end(), frac.begin(), frac.end());
        }
        return;
    }

    const int lead_zeros = -int_len;
    if (lead_zeros >= 12) {
        out.push_back('0');
        return;
    }
    while (!digits.empty() && digits.back() == '0') {
        digits.pop_back();
    }
    if (digits.empty()) {
        out.push_back('0');
        return;
    }
    if (negative) out.push_back('-');
    out.push_back('0');
    out.push_back('.');
    out.insert(out.end(), static_cast<size_t>(lead_zeros), '0');
    out.insert(out.end(), digits.begin(), digits.end());
}

} // namespace

// CubismNativeFramework's CubismJson::ParseNumeric only accepts '\n' or ',' after numbers,
// rejects spaces/'}'/']', scientific notation, and \uXXXX escapes, and does not strip UTF-8 BOM.
std::vector<uint8_t> normalize_json_for_cubism(const std::vector<uint8_t>& input) {
    size_t i = 0;
    if (input.size() >= 3 && input[0] == 0xEF && input[1] == 0xBB && input[2] == 0xBF) {
        i = 3;
    }

    std::vector<uint8_t> out;
    out.reserve(input.size() + input.size() / 8 + 16);

    while (i < input.size()) {
        const uint8_t c = input[i];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            ++i;
            continue;
        }
        if (c == '"') {
            out.push_back('"');
            ++i;
            while (i < input.size()) {
                const uint8_t sc = input[i++];
                if (sc == '"') {
                    out.push_back('"');
                    break;
                }
                if (sc == '\\' && i < input.size()) {
                    const uint8_t esc = input[i++];
                    if (esc == 'u') {
                        uint32_t cp = 0;
                        if (parse_hex4(input, i, cp)) {
                            i += 4;
                            if (cp >= 0xD800u && cp <= 0xDBFFu &&
                                i + 6 <= input.size() && input[i] == '\\' && input[i + 1] == 'u') {
                                uint32_t low = 0;
                                if (parse_hex4(input, i + 2, low) && low >= 0xDC00u && low <= 0xDFFFu) {
                                    cp = 0x10000u + (((cp - 0xD800u) << 10) | (low - 0xDC00u));
                                    i += 6;
                                }
                            }
                            append_json_codepoint(out, cp);
                            continue;
                        }
                    }
                    out.push_back('\\');
                    out.push_back(esc);
                } else {
                    out.push_back(sc);
                }
            }
            continue;
        }
        if (c == '{' || c == '[' || c == ',') {
            out.push_back(c);
            out.push_back('\n');
            ++i;
            continue;
        }
        if (c == '}' || c == ']') {
            if (!out.empty() && out.back() != '\n') {
                out.push_back('\n');
            }
            out.push_back(c);
            ++i;
            continue;
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            const size_t start = i;
            ++i;
            while (i < input.size()) {
                const uint8_t nc = input[i];
                if ((nc >= '0' && nc <= '9') || nc == '.' || nc == '-' || nc == '+' || nc == 'e' || nc == 'E') {
                    ++i;
                } else {
                    break;
                }
            }
            append_normalized_number(
                out,
                std::string_view(reinterpret_cast<const char*>(input.data() + start), i - start));
            continue;
        }
        out.push_back(c);
        ++i;
    }

    return out;
}

bool read_cubism_json_bytes(
    const std::filesystem::path& path,
    size_t max_bytes,
    std::vector<uint8_t>& out,
    std::string& err) {
    if (!read_file_bytes(path, max_bytes, out, err)) {
        return false;
    }
    out = normalize_json_for_cubism(out);
    return true;
}

} // namespace fl2d
