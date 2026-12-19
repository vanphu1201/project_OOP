#include "domain/interfaces/IAuditLogger.h"
#include "fakes/FakeAuditLogger.h"
#include "infrastructure/logging/FileAuditLogger.h"

#include <chrono>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using logistics::AffectedObjectChange;
using logistics::AuditActionKind;
using logistics::AuditLogEntry;
using logistics::DateTime;
using logistics::FakeAuditLogger;
using logistics::FileAuditLogger;
using logistics::IAuditLogger;

namespace fs = std::filesystem;

int g_passed = 0;
int g_failed = 0;

void expectTrue(bool condition, const std::string& label) {
    if (condition) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] " << label << '\n';
    }
}

template <typename T>
void expectEqual(const T& actual, const T& expected, const std::string& label) {
    if (actual == expected) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] " << label << '\n';
    }
}

template <typename Fn>
void expectThrowsInvalidArgument(Fn&& fn, const std::string& label) {
    try {
        fn();
        ++g_failed;
        std::cerr << "[FAIL] " << label << " (expected std::invalid_argument)\n";
    } catch (const std::invalid_argument&) {
        ++g_passed;
    } catch (...) {
        ++g_failed;
        std::cerr << "[FAIL] " << label << " (unexpected exception type)\n";
    }
}

// Guard RAII dọn tệp tạm sau khi kiểm thử xong (không bao giờ để rác trong repo).
class TempFileGuard {
public:
    explicit TempFileGuard(const std::string& prefix) {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = fs::temp_directory_path() / (prefix + "_" + std::to_string(stamp) + ".log");
        fs::remove(path_);
    }

    ~TempFileGuard() {
        std::error_code ec;
        fs::remove(path_, ec);
    }

    TempFileGuard(const TempFileGuard&) = delete;
    TempFileGuard& operator=(const TempFileGuard&) = delete;

    std::string path() const {
        return path_.string();
    }

private:
    fs::path path_;
};

bool appendViaInterface(IAuditLogger& logger, const AuditLogEntry& entry) {
    return logger.append(entry);
}

std::vector<AuditLogEntry> readViaInterface(const IAuditLogger& logger) {
    return logger.readAll();
}

// Nhóm 1: Trường hợp hợp lệ (round-trip đầy đủ, ký tự đặc biệt, Replace C-47, đa hình)
void testAuditLoggerValid() {
    TempFileGuard temp("oop_audit_valid");
    FileAuditLogger fileLogger(temp.path());
    const DateTime ts(2026, 12, 19, 21, 45, 0);

    const AuditLogEntry e1(
        "NVDH",
        ts,
        "CREATE_BOOKING",
        "CORR-100",
        AuditActionKind::Create,
        {AffectedObjectChange("Booking", "BK-100", "", "note=A|B;C,D\\E\nline2")},
        true
    );
    const AuditLogEntry e2(
        "NVCT",
        ts.addMinutes(5),
        "ISSUE_DEBIT_NOTE",
        "CORR-200",
        AuditActionKind::Replace,
        {
            AffectedObjectChange("DebitNote", "DN-OLD", "total=1000", ""),
            AffectedObjectChange("AdjustmentNote", "ADJ-1", "delta=-100", ""),
            AffectedObjectChange("DebitNote", "DN-NEW", "", "total=900,status=ISSUED")
        },
        true
    );
    const AuditLogEntry e3(
        "ADMIN",
        ts.addMinutes(10),
        "UNDO_LAST",
        "CORR-100",
        AuditActionKind::Reject,
        {AffectedObjectChange("UndoStack", "BK-100", "", "")},
        false,
        "Invalid role|code;rejected,now"
    );

    expectTrue(appendViaInterface(fileLogger, e1), "file append e1");
    expectTrue(appendViaInterface(fileLogger, e2), "file append e2");
    expectTrue(appendViaInterface(fileLogger, e3), "file append e3");

    const auto all = readViaInterface(fileLogger);
    expectEqual(all.size(), std::size_t{3}, "file readAll size 3");
    expectTrue(all[0] == e1, "file round-trip e1 with escaped delimiters");
    expectTrue(all[1] == e2, "file round-trip e2 with C-47 3 objects");
    expectTrue(all[2] == e3, "file round-trip e3 reject with invalid role");

    const auto byCorr = fileLogger.findByCorrelationId("CORR-100");
    expectEqual(byCorr.size(), std::size_t{2}, "file findByCorrelationId CORR-100");
    const auto byObj = fileLogger.findByObjectId("DN-NEW");
    expectEqual(byObj.size(), std::size_t{1}, "file findByObjectId DN-NEW");
    expectTrue(byObj[0] == e2, "file findByObjectId matches e2");

    // FakeAuditLogger qua cùng interface IAuditLogger
    FakeAuditLogger fakeLogger;
    expectTrue(appendViaInterface(fakeLogger, e1), "fake append e1");
    expectTrue(appendViaInterface(fakeLogger, e2), "fake append e2");
    expectEqual(readViaInterface(fakeLogger).size(), std::size_t{2}, "fake readAll size 2");
    expectEqual(fakeLogger.findByCorrelationId("CORR-200").size(), std::size_t{1}, "fake findByCorrelationId");
    expectEqual(fakeLogger.findByObjectId("BK-100").size(), std::size_t{1}, "fake findByObjectId");
    expectEqual(fakeLogger.entryCount(), std::size_t{2}, "fake entryCount");

    std::cout << "[GROUP] AuditLogger valid: done\n";
}

// Nhóm 2: Trường hợp biên (tệp chưa tồn tại, append-only qua nhiều phiên mở file)
void testAuditLoggerBoundaries() {
    TempFileGuard temp("oop_audit_boundary");
    const DateTime ts(2026, 12, 19, 21, 50, 0);

    // File chưa tồn tại -> trả vector rỗng, không ném lỗi
    FileAuditLogger reader(temp.path());
    expectEqual(reader.readAll().size(), std::size_t{0}, "readAll non-existent file returns empty");

    const AuditLogEntry first(
        "NVDH", ts, "OP1", "C1", AuditActionKind::Create,
        {AffectedObjectChange("Booking", "BK-1", "", "v1")}, true
    );
    const AuditLogEntry second(
        "NVDH", ts.addSeconds(10), "OP2", "C2", AuditActionKind::Update,
        {AffectedObjectChange("Booking", "BK-1", "v1", "v2")}, true
    );

    // Hai instance FileAuditLogger khác nhau cùng ghi vào 1 file -> nối tiếp, không ghi đè (C-48)
    {
        FileAuditLogger writer1(temp.path());
        expectTrue(writer1.append(first), "writer1 append first");
    }
    {
        FileAuditLogger writer2(temp.path());
        expectTrue(writer2.append(second), "writer2 append second");
    }

    const auto loaded = reader.readAll();
    expectEqual(loaded.size(), std::size_t{2}, "append-only preserves both entries");
    expectTrue(loaded[0] == first && loaded[1] == second, "append-only preserves order");

    std::cout << "[GROUP] AuditLogger boundaries: done\n";
}

// Nhóm 3: Cố tình vi phạm & mô phỏng lỗi lưu trữ (EC-17)
void testAuditLoggerViolations() {
    expectThrowsInvalidArgument([]() { FileAuditLogger(""); }, "empty filePath rejected");
    expectThrowsInvalidArgument([]() { FileAuditLogger("   "); }, "whitespace filePath rejected");

    const DateTime ts(2026, 12, 19, 21, 55, 0);
    const AuditLogEntry sample(
        "NVDH", ts, "CREATE", "CORR-ERR", AuditActionKind::Create,
        {AffectedObjectChange("Booking", "BK-ERR", "", "v1")}, true
    );

    // FileAuditLogger trỏ tới thư mục không tồn tại -> trả false an toàn (EC-17)
    const fs::path badPath = fs::temp_directory_path() / "nonexistent_oop_dir_123456" / "audit.log";
    FileAuditLogger badLogger(badPath.string());
    expectTrue(!badLogger.append(sample), "FileAuditLogger returns false on invalid directory");

    // FakeAuditLogger giả lập lỗi một lần và lỗi liên tục (EC-17)
    FakeAuditLogger fakeLogger;
    fakeLogger.setFailNextAppend(true);
    expectTrue(!fakeLogger.append(sample), "FakeAuditLogger failNextAppend returns false");
    expectEqual(fakeLogger.entryCount(), std::size_t{0}, "FakeAuditLogger unchanged after failed append");
    expectTrue(fakeLogger.append(sample), "FakeAuditLogger succeeds on next call after one-shot failure");
    expectEqual(fakeLogger.entryCount(), std::size_t{1}, "FakeAuditLogger records valid entry");

    fakeLogger.setAlwaysFailAppend(true);
    expectTrue(!fakeLogger.append(sample), "FakeAuditLogger alwaysFailAppend returns false");
    expectEqual(fakeLogger.entryCount(), std::size_t{1}, "FakeAuditLogger keeps count unchanged");

    std::cout << "[GROUP] AuditLogger violations & EC-17: done\n";
}

} // namespace

int main() {
    std::cout << "=== Running AuditLoggerTest ===\n";
    testAuditLoggerValid();
    testAuditLoggerBoundaries();
    testAuditLoggerViolations();
    std::cout << "=== SUMMARY: " << g_passed << " passed, " << g_failed << " failed ===\n";
    return g_failed == 0 ? 0 : 1;
}
