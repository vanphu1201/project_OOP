#pragma once

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>

namespace logistics::text {

// Kiểm tra ký tự khoảng trắng ASCII chuẩn (độc lập locale, an toàn với chuỗi UTF-8).
constexpr bool isAsciiWhitespace(char ch) noexcept {
    return ch == ' ' || ch == '\t' || ch == '\n' ||
           ch == '\r' || ch == '\f' || ch == '\v';
}

// Loại bỏ khoảng trắng ASCII ở đầu và cuối chuỗi.
inline std::string trimAscii(std::string_view input) {
    std::size_t first = 0;
    while (first < input.size() && isAsciiWhitespace(input[first])) {
        ++first;
    }

    std::size_t last = input.size();
    while (last > first && isAsciiWhitespace(input[last - 1])) {
        --last;
    }

    return std::string(input.substr(first, last - first));
}

// Trim khoảng trắng hai đầu; trả về std::nullopt nếu chuỗi kết quả rỗng.
inline std::optional<std::string> trimToOptional(std::string_view input) {
    std::string trimmed = trimAscii(input);
    if (trimmed.empty()) {
        return std::nullopt;
    }
    return trimmed;
}

// Trim khoảng trắng hai đầu và yêu cầu chuỗi không rỗng; giữ nguyên khoảng trắng bên trong.
inline std::string requireNonBlank(std::string_view value, std::string_view fieldName) {
    std::string trimmed = trimAscii(value);
    if (trimmed.empty()) {
        throw std::invalid_argument(std::string(fieldName) + " must not be empty or whitespace.");
    }
    return trimmed;
}

// Trim khoảng trắng ASCII hai đầu; trả về std::nullopt nếu rỗng hoặc chứa khoảng trắng bên trong.
inline std::optional<std::string> tryNormalizeIdentifier(std::string_view value) {
    std::string trimmed = trimAscii(value);
    if (trimmed.empty()) {
        return std::nullopt;
    }
    for (char ch : trimmed) {
        if (isAsciiWhitespace(ch)) {
            return std::nullopt;
        }
    }
    return trimmed;
}

// Yêu cầu chuỗi không rỗng sau khi trim và không chứa khoảng trắng bên trong (dùng cho mã định danh).
inline std::string requireIdentifier(std::string_view value, std::string_view fieldName) {
    std::string trimmed = requireNonBlank(value, fieldName);
    for (char ch : trimmed) {
        if (isAsciiWhitespace(ch)) {
            throw std::invalid_argument(std::string(fieldName) + " must not contain internal whitespace.");
        }
    }
    return trimmed;
}

// Phân tích chặt chẽ số nguyên 64-bit bằng std::from_chars (độc lập locale, an toàn tràn số,
// từ chối khoảng trắng đầu/cuối, dấu '+' đầu chuỗi và mọi ký tự dư).
inline std::optional<std::int64_t> tryParseStrictInt64(std::string_view text) noexcept {
    if (text.empty()) {
        return std::nullopt;
    }
    std::int64_t value = 0;
    const char* begin = text.data();
    const char* end = begin + text.size();
    const auto [ptr, ec] = std::from_chars(begin, end, value, 10);
    if (ec != std::errc{} || ptr != end) {
        return std::nullopt;
    }
    return value;
}

} // namespace logistics::text
