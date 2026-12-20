#include "infrastructure/persistence/codecs/CustomerCodec.h"

#include "infrastructure/persistence/codecs/BookingCustomerCodecUtils.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using logistics::Customer;
using logistics::CustomerCodec;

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

bool sameCustomer(const Customer& a, const Customer& b) {
    return a.getCustomerId() == b.getCustomerId() &&
           a.getFullName() == b.getFullName() &&
           a.getPhoneNumber() == b.getPhoneNumber();
}

struct TempDirGuard {
    std::filesystem::path dir;

    explicit TempDirGuard(const std::string& name)
        : dir(std::filesystem::temp_directory_path() / name) {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        std::filesystem::create_directories(dir);
    }

    ~TempDirGuard() noexcept {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }
};

void testRoundTripStreamAndSpecialCharacters() {
    const std::vector<Customer> originals = {
        Customer("KH-001", "Nguyễn Văn An", "0901234567"),
        Customer("KH-002", "Công ty A|B;C,D\\E\nChi nhánh\r2", "0987654321"),
        Customer("KH-003", "Alpha\\Box\\", "0123456789")
    };

    // Round-trip từng dòng.
    for (const Customer& orig : originals) {
        const std::string line = CustomerCodec::serializeLine(orig);
        check(line.find('\n') == std::string::npos && line.find('\r') == std::string::npos,
              "serialized Customer line stays single-line");
        const Customer decoded = CustomerCodec::deserializeLine(line);
        check(sameCustomer(orig, decoded), "single-line Customer round-trip exact");
    }

    // P2-06: Gọi trực tiếp deserializeLine() với '\r' cuối dòng và UTF-8 BOM "\xEF\xBB\xBF".
    {
        const Customer& target = originals[0];
        const std::string rawLine = CustomerCodec::serializeLine(target);
        check(sameCustomer(target, CustomerCodec::deserializeLine(rawLine + "\r")),
              "P2-06: CustomerCodec::deserializeLine strips trailing CR");
        check(sameCustomer(target, CustomerCodec::deserializeLine(std::string("\xEF\xBB\xBF") + rawLine)),
              "P2-06: CustomerCodec::deserializeLine strips UTF-8 BOM prefix");
        check(sameCustomer(target,
                           CustomerCodec::deserializeLine(std::string("\xEF\xBB\xBF") + rawLine + "\r")),
              "P2-06: CustomerCodec::deserializeLine strips both UTF-8 BOM and trailing CR");

        std::istringstream bomStream(std::string("\xEF\xBB\xBF") + rawLine + "\r\n");
        const std::vector<Customer> bomLoaded = CustomerCodec::readAll(bomStream);
        check(bomLoaded.size() == 1 && sameCustomer(target, bomLoaded[0]),
              "P2-06: CustomerCodec::readAll handles UTF-8 BOM with CRLF");

        std::istringstream bomOnlyStream("\xEF\xBB\xBF\r\n");
        check(CustomerCodec::readAll(bomOnlyStream).empty(),
              "P2-06: CustomerCodec::readAll treats BOM-only file as empty");
    }

    // Round-trip danh sách qua stream (kèm CRLF và dòng trống).
    std::ostringstream out;
    CustomerCodec::writeAll(out, originals);
    std::string withCrlf;
    for (char ch : out.str()) {
        if (ch == '\n') {
            withCrlf += "\r\n\r\n";
        } else {
            withCrlf += ch;
        }
    }

    std::istringstream in(withCrlf);
    const std::vector<Customer> loaded = CustomerCodec::readAll(in);
    check(loaded.size() == originals.size(), "readAll preserves Customer count");
    for (std::size_t i = 0; i < originals.size(); ++i) {
        check(sameCustomer(originals[i], loaded[i]), "stream Customer round-trip exact");
    }
}

void testFilePersistenceAndAtomicOverwrite() {
    TempDirGuard guard("logistics_fcl_customer_codec_test");
    const std::filesystem::path dataFile = guard.dir / "sub" / "customers.dat";

    // Tệp chưa tồn tại -> trả vector rỗng.
    check(CustomerCodec::loadFromFile(dataFile).empty(),
          "loadFromFile returns empty when file does not exist");

    // Ghi lần đầu (tự tạo thư mục cha).
    const std::vector<Customer> batch1 = {
        Customer("KH-10", "Trần Bình", "0911111111"),
        Customer("KH-20", "Lê Cường | Phòng XNK", "0922222222")
    };
    CustomerCodec::saveToFile(dataFile, batch1);
    check(std::filesystem::exists(dataFile), "data file created");
    check(!std::filesystem::exists(std::filesystem::path(dataFile.string() + ".tmp")),
          "no leftover .tmp file after first save");

    const std::vector<Customer> loaded1 = CustomerCodec::loadFromFile(dataFile);
    check(loaded1.size() == 2 && sameCustomer(loaded1[0], batch1[0]) &&
              sameCustomer(loaded1[1], batch1[1]),
          "first saveToFile/loadFromFile matches");

    // Ghi đè nguyên tử lên tệp đã tồn tại (bắt buộc hoạt động đúng trên Windows/MinGW).
    const Customer cNew("KH-30", "Phạm Dung, Công ty Z", "0933333333");
    const std::vector<const Customer*> batch2Ptrs = {&cNew};
    CustomerCodec::saveToFile(dataFile, batch2Ptrs);
    check(!std::filesystem::exists(std::filesystem::path(dataFile.string() + ".tmp")),
          "no leftover .tmp file after overwrite");

    const std::vector<Customer> loaded2 = CustomerCodec::loadFromFile(dataFile);
    check(loaded2.size() == 1 && sameCustomer(loaded2[0], cNew),
          "atomic overwrite replaces existing file completely");

    // Ghi đè bằng danh sách rỗng -> đọc lại trả vector rỗng.
    CustomerCodec::saveToFile(dataFile, std::vector<Customer>{});
    check(CustomerCodec::loadFromFile(dataFile).empty(),
          "atomic overwrite with empty list succeeds");

    // Đường dẫn là thư mục -> cả loadFromFile và saveToFile đều ném std::runtime_error.
    checkThrows<std::runtime_error>(
        [&] { (void)CustomerCodec::loadFromFile(guard.dir); },
        "loadFromFile rejects directory path");
    checkThrows<std::runtime_error>(
        [&] { CustomerCodec::saveToFile(guard.dir, batch1); },
        "saveToFile rejects directory path");
    checkThrows<std::runtime_error>(
        [&] { (void)CustomerCodec::loadFromFile(std::filesystem::path{}); },
        "loadFromFile rejects empty path");
}

void testCorruptedAndInvalidData() {
    // Sai số cột.
    checkThrows<std::runtime_error>(
        [] { (void)CustomerCodec::deserializeLine("KH-01|Nguyen Van A"); },
        "reject 2-column Customer line");
    checkThrows<std::runtime_error>(
        [] { (void)CustomerCodec::deserializeLine("KH-01|Nguyen Van A|0901234567|EXTRA"); },
        "reject 4-column Customer line");

    // Lỗi escape.
    checkThrows<std::runtime_error>(
        [] { (void)CustomerCodec::deserializeLine("KH-01|Bad\\qEscape|0901234567"); },
        "reject invalid escape sequence");
    checkThrows<std::runtime_error>(
        [] { (void)CustomerCodec::deserializeLine("KH-01|TrailingBackslash|0901234567\\"); },
        "reject trailing backslash");

    // Vi phạm bất biến Customer.
    checkThrows<std::invalid_argument>(
        [] { (void)CustomerCodec::deserializeLine("|Nguyen Van A|0901234567"); },
        "reject empty customerId");
    checkThrows<std::invalid_argument>(
        [] { (void)CustomerCodec::deserializeLine("KH 01|Nguyen Van A|0901234567"); },
        "reject customerId with internal whitespace");
    checkThrows<std::runtime_error>(
        [] { (void)CustomerCodec::deserializeLine(" KH-01 |Nguyen Van A|0901234567"); },
        "reject unnormalized surrounding whitespace in customerId");
    checkThrows<std::invalid_argument>(
        [] { (void)CustomerCodec::deserializeLine("KH-01|   |0901234567"); },
        "reject blank fullName");
    checkThrows<std::invalid_argument>(
        [] { (void)CustomerCodec::deserializeLine("KH-01|Nguyen Van A|090123456"); },
        "reject 9-digit phoneNumber");
    checkThrows<std::invalid_argument>(
        [] { (void)CustomerCodec::deserializeLine("KH-01|Nguyen Van A| 0901234567"); },
        "reject phoneNumber with leading space");

    // Trùng khóa chính customerId khi đọc và khi ghi.
    {
        std::istringstream dupIn("KH-01|A|0901234567\nKH-01|B|0987654321\n");
        checkThrows<std::runtime_error>(
            [&] { (void)CustomerCodec::readAll(dupIn); },
            "readAll rejects duplicate customerId");
    }
    {
        std::ostringstream dupOut;
        const std::vector<Customer> dupList = {
            Customer("KH-01", "A", "0901234567"),
            Customer("KH-01", "B", "0987654321")
        };
        checkThrows<std::runtime_error>(
            [&] { CustomerCodec::writeAll(dupOut, dupList); },
            "writeAll rejects duplicate customerId");
    }

    // Con trỏ null trong writeAll.
    {
        std::ostringstream nullOut;
        const std::vector<const Customer*> nullList = {nullptr};
        checkThrows<std::invalid_argument>(
            [&] { CustomerCodec::writeAll(nullOut, nullList); },
            "writeAll rejects null Customer pointer");
    }

    // Lỗi ostream badbit khi ghi và dòng cuối không có '\n' khi đọc.
    {
        std::ostringstream badOut;
        badOut.setstate(std::ios::badbit);
        const std::vector<Customer> single = {Customer("KH-BAD", "Test", "0901234567")};
        checkThrows<std::runtime_error>(
            [&] { CustomerCodec::writeAll(badOut, single); },
            "CustomerCodec::writeAll rejects badbit ostream");
    }
    {
        std::istringstream noTrailingNewline("KH-01|Nguyen Van A|0901234567");
        const std::vector<Customer> loaded = CustomerCodec::readAll(noTrailingNewline);
        check(loaded.size() == 1 && loaded[0].getCustomerId() == "KH-01",
              "CustomerCodec::readAll handles final line without trailing newline");
    }
}

void testCodecUtilsEdgeCases() {
    using namespace logistics::codec_utils;

    // 1. parseStrictInt64: đúng biên INT64_MAX / INT64_MIN, tràn số, '+', '-', rỗng, khoảng trắng.
    check(parseStrictInt64("9223372036854775807") == std::numeric_limits<std::int64_t>::max(),
          "parseStrictInt64 parses INT64_MAX");
    check(parseStrictInt64("-9223372036854775808") == std::numeric_limits<std::int64_t>::min(),
          "parseStrictInt64 parses INT64_MIN");
    check(parseStrictInt64("0") == 0, "parseStrictInt64 parses 0");
    check(parseStrictInt64("-0") == 0, "parseStrictInt64 parses -0");

    checkThrows<std::runtime_error>(
        [] { (void)parseStrictInt64("9223372036854775808"); },
        "parseStrictInt64 rejects INT64_MAX + 1 overflow");
    checkThrows<std::runtime_error>(
        [] { (void)parseStrictInt64("-9223372036854775809"); },
        "parseStrictInt64 rejects INT64_MIN - 1 underflow");
    checkThrows<std::runtime_error>(
        [] { (void)parseStrictInt64("+100"); },
        "parseStrictInt64 rejects leading '+'");
    checkThrows<std::runtime_error>(
        [] { (void)parseStrictInt64("-"); },
        "parseStrictInt64 rejects standalone '-'");
    checkThrows<std::runtime_error>(
        [] { (void)parseStrictInt64(""); },
        "parseStrictInt64 rejects empty");
    checkThrows<std::runtime_error>(
        [] { (void)parseStrictInt64(" 100"); },
        "parseStrictInt64 rejects leading space");
    checkThrows<std::runtime_error>(
        [] { (void)parseStrictInt64("100 "); },
        "parseStrictInt64 rejects trailing space");

    // 2. Escape lồng nhau: nhiều dấu '\\' liên tiếp trước delimiter, "\\n" literal vs '\n' thật.
    {
        // "A\\\\|B" có 2 backslash (đã escape thành \\\\) nên '|' là delimiter thật -> tách 2 trường.
        const auto splitEven = splitEscapedCodecFields("A\\\\|B", '|');
        check(splitEven.size() == 2 &&
                  unescapeCodecField(splitEven[0]) == "A\\" &&
                  unescapeCodecField(splitEven[1]) == "B",
              "splitEscapedCodecFields splits on delimiter after even backslashes (\\\\|)");

        // "A\\\\\\|B" có 3 backslash (\\\\ rồi \|) nên '|' bị escape -> giữ nguyên 1 trường "A\\|B".
        const auto splitOdd = splitEscapedCodecFields("A\\\\\\|B", '|');
        check(splitOdd.size() == 1 && unescapeCodecField(splitOdd[0]) == "A\\|B",
              "splitEscapedCodecFields keeps escaped delimiter after odd backslashes (\\\\\\|)");

        // Phân biệt chuỗi chữ đen "\\n" (2 ký tự) với ký tự xuống dòng thật '\n' (1 ký tự).
        const std::string literalBackslashN = "\\n";
        const std::string realNewline = "\n";
        const std::string escLit = escapeCodecField(literalBackslashN);
        const std::string escReal = escapeCodecField(realNewline);
        check(escLit == "\\\\n" && escReal == "\\n" && escLit != escReal,
              "escapeCodecField distinguishes literal \\n from real newline");
        check(unescapeCodecField(escLit) == literalBackslashN,
              "unescapeCodecField round-trips literal \\n");
        check(unescapeCodecField(escReal) == realNewline,
              "unescapeCodecField round-trips real newline");

        // Round-trip tổng hợp qua CustomerCodec với tổ hợp \\\\|, \\\\\\|, \\n và \n thật.
        const Customer tricky("KH-ESC", "A\\|B\\\\|C\\nLiteral\nReal\rCR\\", "0901234567");
        const Customer decoded = CustomerCodec::deserializeLine(CustomerCodec::serializeLine(tricky));
        check(sameCustomer(tricky, decoded),
              "CustomerCodec round-trips complex consecutive backslashes and newlines");
    }

    // 3. readNonEmptyCodecLines: dòng cuối không có '\n' và lỗi badbit.
    {
        std::istringstream in("line1\r\n\r\nline2");
        const auto lines = readNonEmptyCodecLines(in);
        check(lines.size() == 2 && lines[0] == "line1" && lines[1] == "line2",
              "readNonEmptyCodecLines preserves final line without trailing newline");
    }
    {
        std::istringstream badIn("line1\n");
        badIn.setstate(std::ios::badbit);
        checkThrows<std::runtime_error>(
            [&] { (void)readNonEmptyCodecLines(badIn); },
            "readNonEmptyCodecLines throws on badbit stream");
    }

    // 4. Lỗi ghi file (thư mục hoặc file cha là regular file) không để sót tệp .tmp.
    {
        TempDirGuard guard("logistics_fcl_codec_utils_err_test");
        const std::filesystem::path blockerFile = guard.dir / "not_a_dir";
        {
            std::ofstream out(blockerFile, std::ios::binary);
            out << "block";
        }
        const std::filesystem::path impossibleTarget = blockerFile / "customers.dat";
        checkThrows<std::runtime_error>(
            [&] { writeFileAtomically(impossibleTarget, "data\n"); },
            "writeFileAtomically fails when parent path is a regular file");
        check(!std::filesystem::exists(std::filesystem::path(guard.dir.string() + ".tmp")),
              "no stray .tmp file left on parent creation failure");

        // Ghi lỗi lên đường dẫn là thư mục không tạo hoặc để sót .tmp.
        checkThrows<std::runtime_error>(
            [&] { writeFileAtomically(guard.dir, "data\n"); },
            "writeFileAtomically rejects directory target");
        check(!std::filesystem::exists(std::filesystem::path(guard.dir.string() + ".tmp")),
              "no stray .tmp file left when target is directory");

        // Ghi lỗi khi đích .tmp bị chặn bởi một thư mục cùng tên "<target>.tmp" -> không làm hỏng tệp đích cũ.
        const std::filesystem::path existingTarget = guard.dir / "protected.dat";
        writeFileAtomically(existingTarget, "OLD_CONTENT\n");
        const std::filesystem::path blockedTmpDir = std::filesystem::path(existingTarget.string() + ".tmp");
        std::filesystem::create_directory(blockedTmpDir);
        checkThrows<std::runtime_error>(
            [&] { writeFileAtomically(existingTarget, "NEW_CONTENT\n"); },
            "writeFileAtomically fails cleanly when temp file cannot be opened");
        const auto preserved = readLinesFromCodecFile(existingTarget);
        check(preserved.has_value() && preserved->size() == 1 && (*preserved)[0] == "OLD_CONTENT",
              "existing target file remains intact when atomic write fails");
    }
}

} // namespace

int main() {
    testRoundTripStreamAndSpecialCharacters();
    testFilePersistenceAndAtomicOverwrite();
    testCorruptedAndInvalidData();
    testCodecUtilsEdgeCases();

    if (g_failedChecks != 0) {
        std::cerr << "CustomerCodecTest failed with " << g_failedChecks << " error(s).\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
