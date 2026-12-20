#include "domain/common/StringUtils.h"

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

using logistics::text::isAsciiWhitespace;
using logistics::text::requireIdentifier;
using logistics::text::requireNonBlank;
using logistics::text::trimAscii;
using logistics::text::trimToOptional;
using logistics::text::tryNormalizeIdentifier;
using logistics::text::tryParseStrictInt64;

// Kiểm tra constexpr ở mức biên dịch cho đủ 6 ký tự khoảng trắng ASCII và ký tự không phải khoảng trắng.
static_assert(isAsciiWhitespace(' '), "' ' must be ASCII whitespace");
static_assert(isAsciiWhitespace('\t'), "'\\t' must be ASCII whitespace");
static_assert(isAsciiWhitespace('\r'), "'\\r' must be ASCII whitespace");
static_assert(isAsciiWhitespace('\n'), "'\\n' must be ASCII whitespace");
static_assert(isAsciiWhitespace('\f'), "'\\f' must be ASCII whitespace");
static_assert(isAsciiWhitespace('\v'), "'\\v' must be ASCII whitespace");
static_assert(!isAsciiWhitespace('\0'), "'\\0' must not be ASCII whitespace");
static_assert(!isAsciiWhitespace('A'), "'A' must not be ASCII whitespace");
static_assert(!isAsciiWhitespace(static_cast<char>(0xA0)), "0xA0 (UTF-8 NBSP byte) must not be ASCII whitespace");
static_assert(!isAsciiWhitespace(static_cast<char>(0xC2)), "0xC2 (UTF-8 leading byte) must not be ASCII whitespace");

int g_failedChecks = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << '\n';
        ++g_failedChecks;
    }
}

template <typename ExceptionType, typename Fn>
void checkThrows(Fn&& fn, const char* message) {
    try {
        fn();
        std::cerr << "[FAIL] Expected exception not thrown: " << message << '\n';
        ++g_failedChecks;
    } catch (const ExceptionType&) {
        // Hợp lệ.
    } catch (...) {
        std::cerr << "[FAIL] Unexpected exception type: " << message << '\n';
        ++g_failedChecks;
    }
}

void testTrimAsciiAndOptional() {
    // Chuỗi rỗng và toàn bộ 6 ký tự khoảng trắng ASCII.
    check(trimAscii("").empty(), "trimAscii handles empty string");
    check(trimAscii(" \t\r\n\f\v").empty(), "trimAscii strips all 6 ASCII whitespaces");
    check(!trimToOptional("").has_value(), "trimToOptional returns nullopt for empty");
    check(!trimToOptional(" \t\r\n\f\v").has_value(),
          "trimToOptional returns nullopt for all 6 ASCII whitespaces");

    // Chuỗi UTF-8 tiếng Việt và khoảng trắng bên trong được bảo toàn.
    const std::string vn = " \t\f\vNguyễn Văn Á — Gạo ST25\r\n ";
    check(trimAscii(vn) == "Nguyễn Văn Á — Gạo ST25",
          "trimAscii preserves UTF-8 Vietnamese and internal spaces");
    const std::optional<std::string> vnOpt = trimToOptional(vn);
    check(vnOpt.has_value() && *vnOpt == "Nguyễn Văn Á — Gạo ST25",
          "trimToOptional preserves UTF-8 Vietnamese");

    // UTF-8 Non-Breaking Space (U+00A0 = 0xC2 0xA0) không bị cắt và không gây UB.
    const std::string nbspOnly = "\xC2\xA0";
    check(trimAscii(nbspOnly) == nbspOnly, "trimAscii does not strip UTF-8 NBSP");
    check(trimToOptional(nbspOnly) == std::optional<std::string>(nbspOnly),
          "trimToOptional preserves standalone UTF-8 NBSP");

    const std::string wrappedNbsp = " \t\xC2\xA0" "Nguyễn" "\xC2\xA0" "An\r\n ";
    check(trimAscii(wrappedNbsp) == "\xC2\xA0" "Nguyễn" "\xC2\xA0" "An",
          "trimAscii trims only ASCII whitespace around UTF-8 NBSP");

    // Chuỗi string_view chứa byte '\0' nhúng bên trong (embedded NUL).
    const char rawWithNul[] = {' ', '\t', 'A', '\0', 'B', '\r', '\n'};
    const std::string_view svWithNul(rawWithNul, sizeof(rawWithNul));
    const std::string trimmedNul = trimAscii(svWithNul);
    const std::string expectedNul(std::string_view("A\0B", 3));
    check(trimmedNul.size() == 3 && trimmedNul == expectedNul,
          "trimAscii preserves embedded NUL inside string_view");

    const char rawOnlyNul[] = {' ', '\0', '\t'};
    const std::string_view svOnlyNul(rawOnlyNul, sizeof(rawOnlyNul));
    const std::optional<std::string> optOnlyNul = trimToOptional(svOnlyNul);
    check(optOnlyNul.has_value() && optOnlyNul->size() == 1 && (*optOnlyNul)[0] == '\0',
          "trimToOptional treats embedded NUL as non-whitespace byte");
}

void testRequireNonBlankAndIdentifier() {
    // requireNonBlank hợp lệ và từ chối rỗng/khoảng trắng.
    check(requireNonBlank(" \f\vCông ty XNK\t\r\n", "name") == "Công ty XNK",
          "requireNonBlank trims ASCII whitespace and keeps UTF-8");
    check(requireNonBlank("\xC2\xA0", "name") == "\xC2\xA0",
          "requireNonBlank keeps UTF-8 NBSP");
    checkThrows<std::invalid_argument>(
        [] { (void)requireNonBlank("", "name"); },
        "requireNonBlank rejects empty");
    checkThrows<std::invalid_argument>(
        [] { (void)requireNonBlank(" \t\r\n\f\v", "name"); },
        "requireNonBlank rejects all 6 ASCII whitespaces");

    // requireIdentifier hợp lệ.
    check(requireIdentifier(" \t\f\vBKG-0001\r\n ", "bookingId") == "BKG-0001",
          "requireIdentifier trims surrounding ASCII whitespace");

    // requireIdentifier từ chối rỗng và đủ 6 loại khoảng trắng ASCII bên trong.
    checkThrows<std::invalid_argument>(
        [] { (void)requireIdentifier("", "id"); },
        "requireIdentifier rejects empty");
    checkThrows<std::invalid_argument>(
        [] { (void)requireIdentifier(" \t\r\n\f\v", "id"); },
        "requireIdentifier rejects whitespace-only");
    checkThrows<std::invalid_argument>(
        [] { (void)requireIdentifier("ID 01", "id"); },
        "requireIdentifier rejects internal space");
    checkThrows<std::invalid_argument>(
        [] { (void)requireIdentifier("ID\t01", "id"); },
        "requireIdentifier rejects internal tab");
    checkThrows<std::invalid_argument>(
        [] { (void)requireIdentifier("ID\r01", "id"); },
        "requireIdentifier rejects internal CR");
    checkThrows<std::invalid_argument>(
        [] { (void)requireIdentifier("ID\n01", "id"); },
        "requireIdentifier rejects internal LF");
    checkThrows<std::invalid_argument>(
        [] { (void)requireIdentifier("ID\f01", "id"); },
        "requireIdentifier rejects internal FF");
    checkThrows<std::invalid_argument>(
        [] { (void)requireIdentifier("ID\v01", "id"); },
        "requireIdentifier rejects internal VT");

    // Embedded NUL không phải khoảng trắng ASCII -> được giữ nguyên an toàn.
    const std::string_view idWithNul("ID\0A", 4);
    const std::string resId = requireIdentifier(idWithNul, "id");
    check(resId.size() == 4 && resId == idWithNul,
          "requireIdentifier handles embedded NUL without UB");
}

void testTryNormalizeIdentifierAndStrictInt64() {
    // DRY-03: tryNormalizeIdentifier
    check(tryNormalizeIdentifier(" \t\f\vBKG-0001\r\n ") == std::optional<std::string>("BKG-0001"),
          "tryNormalizeIdentifier trims surrounding ASCII whitespace");
    check(!tryNormalizeIdentifier("").has_value(), "tryNormalizeIdentifier rejects empty");
    check(!tryNormalizeIdentifier(" \t\r\n\f\v").has_value(),
          "tryNormalizeIdentifier rejects blank");
    check(!tryNormalizeIdentifier("BKG 0001").has_value(),
          "tryNormalizeIdentifier rejects internal space");
    check(!tryNormalizeIdentifier("BKG\t0001").has_value(),
          "tryNormalizeIdentifier rejects internal tab");

    // DRY-03: tryParseStrictInt64 bằng std::from_chars (độc lập locale, an toàn tràn số)
    check(tryParseStrictInt64("0") == std::optional<std::int64_t>(0),
          "tryParseStrictInt64 parses 0");
    check(tryParseStrictInt64("-0") == std::optional<std::int64_t>(0),
          "tryParseStrictInt64 parses -0");
    check(tryParseStrictInt64("42") == std::optional<std::int64_t>(42),
          "tryParseStrictInt64 parses positive int");
    check(tryParseStrictInt64("-42") == std::optional<std::int64_t>(-42),
          "tryParseStrictInt64 parses negative int");
    check(tryParseStrictInt64("9223372036854775807") ==
              std::optional<std::int64_t>(std::numeric_limits<std::int64_t>::max()),
          "tryParseStrictInt64 parses INT64_MAX");
    check(tryParseStrictInt64("-9223372036854775808") ==
              std::optional<std::int64_t>(std::numeric_limits<std::int64_t>::min()),
          "tryParseStrictInt64 parses INT64_MIN");

    check(!tryParseStrictInt64("").has_value(), "tryParseStrictInt64 rejects empty");
    check(!tryParseStrictInt64("-").has_value(), "tryParseStrictInt64 rejects standalone minus");
    check(!tryParseStrictInt64("+100").has_value(), "tryParseStrictInt64 rejects leading plus");
    check(!tryParseStrictInt64(" 100").has_value(), "tryParseStrictInt64 rejects leading space");
    check(!tryParseStrictInt64("100 ").has_value(), "tryParseStrictInt64 rejects trailing space");
    check(!tryParseStrictInt64("12abc").has_value(), "tryParseStrictInt64 rejects trailing text");
    check(!tryParseStrictInt64("1,000").has_value(), "tryParseStrictInt64 rejects grouping comma");
    check(!tryParseStrictInt64("9223372036854775808").has_value(),
          "tryParseStrictInt64 rejects INT64_MAX + 1 overflow");
    check(!tryParseStrictInt64("-9223372036854775809").has_value(),
          "tryParseStrictInt64 rejects INT64_MIN - 1 underflow");
    const std::string_view intWithNul("12\0" "3", 4);
    check(!tryParseStrictInt64(intWithNul).has_value(),
          "tryParseStrictInt64 rejects embedded NUL");
}

} // namespace

int main() {
    testTrimAsciiAndOptional();
    testRequireNonBlankAndIdentifier();
    testTryNormalizeIdentifierAndStrictInt64();

    if (g_failedChecks != 0) {
        std::cerr << "StringUtilsTest failed with " << g_failedChecks << " error(s).\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
