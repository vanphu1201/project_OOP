#include "infrastructure/persistence/codecs/BookingCustomerCodecUtils.h"

#include <fstream>
#include <limits>
#include <stdexcept>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace logistics::codec_utils {

namespace {

std::filesystem::path makeTempFilePath(const std::filesystem::path& targetPath) {
    std::filesystem::path tempPath = targetPath;
    tempPath += ".tmp";
    return tempPath;
}

void removeTempFileQuietly(const std::filesystem::path& tempPath) noexcept {
    std::error_code ec;
    std::filesystem::remove(tempPath, ec);
}

} // namespace

std::string escapeCodecField(std::string_view input) {
    std::string out;
    out.reserve(input.size());
    for (char ch : input) {
        switch (ch) {
            case '\\': out += "\\\\"; break;
            case '|':  out += "\\|";  break;
            case ';':  out += "\\;";  break;
            case ',':  out += "\\,";  break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            default:   out += ch;     break;
        }
    }
    return out;
}

std::string unescapeCodecField(std::string_view input) {
    std::string out;
    out.reserve(input.size());
    for (std::size_t i = 0; i < input.size(); ++i) {
        if (input[i] == '\\') {
            if (i + 1 >= input.size()) {
                throw std::runtime_error("Corrupted codec field: trailing backslash.");
            }
            ++i;
            switch (input[i]) {
                case '\\': out += '\\'; break;
                case '|':  out += '|';  break;
                case ';':  out += ';';  break;
                case ',':  out += ',';  break;
                case 'n':  out += '\n'; break;
                case 'r':  out += '\r'; break;
                default:
                    throw std::runtime_error("Corrupted codec field: invalid escape sequence.");
            }
        } else {
            out += input[i];
        }
    }
    return out;
}

std::vector<std::string> splitEscapedCodecFields(std::string_view input, char delimiter) {
    std::vector<std::string> parts;
    std::string current;
    bool escaped = false;

    for (char ch : input) {
        if (escaped) {
            current += '\\';
            current += ch;
            escaped = false;
        } else if (ch == '\\') {
            escaped = true;
        } else if (ch == delimiter) {
            parts.push_back(std::move(current));
            current.clear();
        } else {
            current += ch;
        }
    }

    if (escaped) {
        throw std::runtime_error("Corrupted codec record: trailing backslash.");
    }

    parts.push_back(std::move(current));
    return parts;
}

std::string_view normalizeCodecLine(std::string_view line) noexcept {
    constexpr std::string_view kUtf8Bom("\xEF\xBB\xBF", 3);
    if (line.size() >= kUtf8Bom.size() && line.substr(0, kUtf8Bom.size()) == kUtf8Bom) {
        line.remove_prefix(kUtf8Bom.size());
    }
    if (!line.empty() && line.back() == '\r') {
        line.remove_suffix(1);
    }
    return line;
}

std::int64_t parseStrictInt64(std::string_view text) {
    if (text.empty()) {
        throw std::runtime_error("Invalid integer field: empty string.");
    }

    std::size_t pos = 0;
    bool negative = false;
    if (text[0] == '-') {
        negative = true;
        pos = 1;
    } else if (text[0] == '+') {
        throw std::runtime_error("Invalid integer field: leading '+' is not allowed.");
    }

    if (pos >= text.size()) {
        throw std::runtime_error("Invalid integer field: missing digits.");
    }

    std::uint64_t magnitude = 0;
    const std::uint64_t maxPositive =
        static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
    const std::uint64_t maxMagnitude = negative ? (maxPositive + 1ULL) : maxPositive;

    for (; pos < text.size(); ++pos) {
        const char ch = text[pos];
        if (ch < '0' || ch > '9') {
            throw std::runtime_error("Invalid integer field: non-digit character.");
        }
        const std::uint64_t digit = static_cast<std::uint64_t>(ch - '0');
        if (magnitude > (maxMagnitude - digit) / 10ULL) {
            throw std::runtime_error("Invalid integer field: 64-bit overflow.");
        }
        magnitude = magnitude * 10ULL + digit;
    }

    if (!negative) {
        return static_cast<std::int64_t>(magnitude);
    }
    if (magnitude == maxPositive + 1ULL) {
        return std::numeric_limits<std::int64_t>::min();
    }
    return -static_cast<std::int64_t>(magnitude);
}

std::vector<std::string> readNonEmptyCodecLines(std::istream& in) {
    std::vector<std::string> lines;
    std::string line;
    bool isFirstLine = true;
    while (std::getline(in, line)) {
        if (isFirstLine) {
            isFirstLine = false;
            constexpr std::string_view kUtf8Bom("\xEF\xBB\xBF", 3);
            if (line.size() >= kUtf8Bom.size() &&
                std::string_view(line).substr(0, kUtf8Bom.size()) == kUtf8Bom) {
                line.erase(0, kUtf8Bom.size());
            }
        }
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        lines.push_back(std::move(line));
    }
    if (in.bad()) {
        throw std::runtime_error("I/O error while reading codec stream.");
    }
    return lines;
}

std::optional<std::vector<std::string>> readLinesFromCodecFile(
    const std::filesystem::path& filePath) {
    if (filePath.empty()) {
        throw std::runtime_error("Codec file path must not be empty.");
    }

    std::error_code ec;
    const std::filesystem::file_status st = std::filesystem::status(filePath, ec);
    if (st.type() == std::filesystem::file_type::not_found) {
        return std::nullopt;
    }
    if (ec) {
        throw std::runtime_error("Failed to inspect codec file status: " + filePath.string());
    }
    if (std::filesystem::is_directory(st)) {
        throw std::runtime_error("Codec file path points to a directory: " + filePath.string());
    }

    // RAII: std::ifstream tự đóng khi thoát hàm kể cả khi có ngoại lệ.
    std::ifstream in(filePath, std::ios::in | std::ios::binary);
    if (!in.is_open()) {
        throw std::runtime_error("Failed to open codec file for reading: " + filePath.string());
    }

    return readNonEmptyCodecLines(in);
}

void writeFileAtomically(const std::filesystem::path& filePath, const std::string& content) {
    if (filePath.empty()) {
        throw std::runtime_error("Codec target file path must not be empty.");
    }

    std::error_code ec;
    if (std::filesystem::is_directory(filePath, ec)) {
        throw std::runtime_error("Codec target path points to a directory: " + filePath.string());
    }

    const std::filesystem::path parent = filePath.parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, ec);
        if (ec) {
            throw std::runtime_error(
                "Failed to create parent directory for codec file: " + parent.string());
        }
    }

    const std::filesystem::path tempPath = makeTempFilePath(filePath);
    {
        // RAII: mở tệp tạm ở chế độ nhị phân để giữ nguyên ký tự xuống dòng LF.
        std::ofstream out(tempPath, std::ios::out | std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            throw std::runtime_error("Failed to open temporary codec file: " + tempPath.string());
        }
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        out.flush();
        if (!out.good()) {
            out.close();
            removeTempFileQuietly(tempPath);
            throw std::runtime_error("Failed to write temporary codec file: " + tempPath.string());
        }
    }

#ifdef _WIN32
    // MoveFileExW với MOVEFILE_REPLACE_EXISTING bảo đảm ghi đè nguyên tử tệp đã tồn tại trên Windows/MinGW.
    const std::wstring wideTemp = tempPath.wstring();
    const std::wstring wideTarget = filePath.wstring();
    if (!MoveFileExW(wideTemp.c_str(),
                     wideTarget.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        removeTempFileQuietly(tempPath);
        throw std::runtime_error("Failed to atomically replace codec file: " + filePath.string());
    }
#else
    std::filesystem::rename(tempPath, filePath, ec);
    if (ec) {
        removeTempFileQuietly(tempPath);
        throw std::runtime_error("Failed to atomically replace codec file: " + filePath.string());
    }
#endif
}

} // namespace logistics::codec_utils
