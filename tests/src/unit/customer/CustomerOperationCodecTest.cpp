#include "infrastructure/persistence/codecs/CustomerOperationCodec.h"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using logistics::CustomerOperation;
using logistics::CustomerOperationCodec;
using logistics::CustomerOperationStatus;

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

bool sameOperation(const CustomerOperation& a, const CustomerOperation& b) {
    return a.getBookingId() == b.getBookingId() &&
           a.getCustomerId() == b.getCustomerId() &&
           a.getStatus() == b.getStatus() &&
           a.getIssuedDebitNoteId() == b.getIssuedDebitNoteId();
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

void testRoundTripAllFourStatuses() {
    CustomerOperation opInProgress("KH-01", "BKG-0001");

    CustomerOperation opPending("KH-01", "BKG-0002");
    opPending.markCancelledPendingDebitNote();

    CustomerOperation opCompleted("KH-02", "BKG-0003");
    opCompleted.markCompleted("DN-0003");

    CustomerOperation opCancelled("KH-02", "BKG-0004");
    opCancelled.markCancelledPendingDebitNote();
    opCancelled.markCancelled("DN-0004");

    const std::vector<CustomerOperation> originals = {
        opInProgress, opPending, opCompleted, opCancelled
    };

    std::ostringstream out;
    CustomerOperationCodec::writeAll(out, originals);

    std::istringstream in(out.str());
    const std::vector<CustomerOperation> loaded = CustomerOperationCodec::readAll(in);
    check(loaded.size() == originals.size(), "readAll preserves all 4 CustomerOperation statuses");
    for (std::size_t i = 0; i < originals.size(); ++i) {
        check(sameOperation(originals[i], loaded[i]), "CustomerOperation round-trip exact");
    }

    // P2-06: Gọi trực tiếp deserializeLine() với '\r' cuối dòng và UTF-8 BOM "\xEF\xBB\xBF".
    for (const CustomerOperation& orig : {opInProgress, opCompleted}) {
        const std::string rawLine = CustomerOperationCodec::serializeLine(orig);
        check(sameOperation(orig, CustomerOperationCodec::deserializeLine(rawLine + "\r")),
              "P2-06: CustomerOperationCodec::deserializeLine strips trailing CR");
        check(sameOperation(orig,
                            CustomerOperationCodec::deserializeLine(
                                std::string("\xEF\xBB\xBF") + rawLine)),
              "P2-06: CustomerOperationCodec::deserializeLine strips UTF-8 BOM prefix");
        check(sameOperation(orig,
                            CustomerOperationCodec::deserializeLine(
                                std::string("\xEF\xBB\xBF") + rawLine + "\r")),
              "P2-06: CustomerOperationCodec::deserializeLine strips both UTF-8 BOM and trailing CR");
    }

    // Kiểm tra lưu / ghi đè / đọc file và lỗi thư mục.
    TempDirGuard guard("logistics_fcl_customer_op_codec_test");
    const std::filesystem::path filePath = guard.dir / "customer_operations.dat";
    check(CustomerOperationCodec::loadFromFile(filePath).empty(),
          "loadFromFile returns empty when missing");

    CustomerOperationCodec::saveToFile(filePath, originals);
    const std::vector<CustomerOperation> fromDisk = CustomerOperationCodec::loadFromFile(filePath);
    check(fromDisk.size() == 4 && sameOperation(fromDisk[3], opCancelled),
          "CustomerOperation file round-trip matches");

    CustomerOperationCodec::saveToFile(filePath, std::vector<const CustomerOperation*>{&opCompleted});
    const std::vector<CustomerOperation> overwritten = CustomerOperationCodec::loadFromFile(filePath);
    check(overwritten.size() == 1 && sameOperation(overwritten[0], opCompleted),
          "CustomerOperation atomic overwrite matches");

    checkThrows<std::runtime_error>(
        [&] { (void)CustomerOperationCodec::loadFromFile(guard.dir); },
        "loadFromFile rejects directory path");
}

void testCorruptedAndInconsistentData() {
    // Sai số cột.
    checkThrows<std::runtime_error>(
        [] { (void)CustomerOperationCodec::deserializeLine("BKG-01|KH-01|InProgress"); },
        "reject 3-column line");
    checkThrows<std::runtime_error>(
        [] { (void)CustomerOperationCodec::deserializeLine("BKG-01|KH-01|InProgress||EXTRA"); },
        "reject 5-column line");

    // Sai trạng thái (kể cả trạng thái của Shipment).
    checkThrows<std::runtime_error>(
        [] { (void)CustomerOperationCodec::deserializeLine("BKG-01|KH-01|InTransit|"); },
        "reject ShipmentStatus value");
    checkThrows<std::runtime_error>(
        [] { (void)CustomerOperationCodec::deserializeLine("BKG-01|KH-01|inprogress|"); },
        "reject wrong-case status");

    // Lệch cặp (status, issuedDebitNoteId).
    checkThrows<std::runtime_error>(
        [] { (void)CustomerOperationCodec::deserializeLine("BKG-01|KH-01|InProgress|DN-01"); },
        "reject InProgress with issuedDebitNoteId");
    checkThrows<std::runtime_error>(
        [] {
            (void)CustomerOperationCodec::deserializeLine(
                "BKG-01|KH-01|CancelledPendingDebitNote|DN-01");
        },
        "reject CancelledPendingDebitNote with issuedDebitNoteId");
    checkThrows<std::runtime_error>(
        [] { (void)CustomerOperationCodec::deserializeLine("BKG-01|KH-01|Completed|"); },
        "reject Completed without issuedDebitNoteId");
    checkThrows<std::runtime_error>(
        [] { (void)CustomerOperationCodec::deserializeLine("BKG-01|KH-01|Cancelled|"); },
        "reject Cancelled without issuedDebitNoteId");

    // ID có khoảng trắng thừa hoặc rỗng.
    checkThrows<std::invalid_argument>(
        [] { (void)CustomerOperationCodec::deserializeLine("|KH-01|InProgress|"); },
        "reject empty bookingId");
    checkThrows<std::runtime_error>(
        [] { (void)CustomerOperationCodec::deserializeLine(" BKG-01 |KH-01|InProgress|"); },
        "reject unnormalized bookingId whitespace");
    checkThrows<std::runtime_error>(
        [] { (void)CustomerOperationCodec::deserializeLine("BKG-01|KH-01|Completed| DN-01 "); },
        "reject unnormalized debitNoteId whitespace");

    // Trùng khóa chính bookingId & con trỏ null.
    {
        std::istringstream dupIn("BKG-01|KH-01|InProgress|\nBKG-01|KH-02|Completed|DN-01\n");
        checkThrows<std::runtime_error>(
            [&] { (void)CustomerOperationCodec::readAll(dupIn); },
            "readAll rejects duplicate bookingId");
    }
    {
        std::ostringstream nullOut;
        checkThrows<std::invalid_argument>(
            [&] {
                CustomerOperationCodec::writeAll(
                    nullOut, std::vector<const CustomerOperation*>{nullptr});
            },
            "writeAll rejects null pointer");
    }

    // Dòng cuối không có '\n', lỗi ostream badbit và lỗi saveToFile không để sót .tmp.
    {
        std::istringstream noNewlineIn("BKG-99|KH-99|Completed|DN-99");
        const std::vector<CustomerOperation> loaded = CustomerOperationCodec::readAll(noNewlineIn);
        check(loaded.size() == 1 && loaded[0].getBookingId() == "BKG-99" &&
                  loaded[0].getStatus() == CustomerOperationStatus::Completed &&
                  loaded[0].getIssuedDebitNoteId() == std::optional<std::string>("DN-99"),
              "CustomerOperationCodec::readAll handles final line without trailing newline");

        std::ostringstream badOut;
        badOut.setstate(std::ios::badbit);
        checkThrows<std::runtime_error>(
            [&] { CustomerOperationCodec::writeAll(badOut, loaded); },
            "CustomerOperationCodec::writeAll rejects badbit ostream");

        TempDirGuard guard("logistics_fcl_customer_op_codec_err_test");
        checkThrows<std::runtime_error>(
            [&] { CustomerOperationCodec::saveToFile(guard.dir, loaded); },
            "CustomerOperationCodec::saveToFile rejects directory target");
        check(!std::filesystem::exists(std::filesystem::path(guard.dir.string() + ".tmp")),
              "CustomerOperationCodec::saveToFile leaves no .tmp on failure");
    }
}

} // namespace

int main() {
    testRoundTripAllFourStatuses();
    testCorruptedAndInconsistentData();

    if (g_failedChecks != 0) {
        std::cerr << "CustomerOperationCodecTest failed with " << g_failedChecks << " error(s).\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
