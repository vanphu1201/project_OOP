#include "infrastructure/persistence/codecs/CustomerCodec.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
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
}

} // namespace

int main() {
    testRoundTripStreamAndSpecialCharacters();
    testFilePersistenceAndAtomicOverwrite();
    testCorruptedAndInvalidData();

    if (g_failedChecks != 0) {
        std::cerr << "CustomerCodecTest failed with " << g_failedChecks << " error(s).\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
