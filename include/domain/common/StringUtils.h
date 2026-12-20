#pragma once

#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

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

} // namespace logistics::text
