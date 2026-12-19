#include "domain/audit/AuditLog.h"
#include "fakes/FakeAuditLogger.h"
#include "fakes/FakeClock.h"

#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using logistics::AffectedObjectChange;
using logistics::AuditActionKind;
using logistics::AuditLog;
using logistics::DateTime;
using logistics::FakeAuditLogger;
using logistics::FakeClock;
using logistics::Role;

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

// Nhóm 1: Chạy cô lập hoàn toàn với FakeClock + FakeAuditLogger (không cần Infrastructure thật — PDF Mục 7.2)
void testAuditLogValid() {
    const DateTime t0(2026, 12, 19, 22, 0, 0);
    FakeClock fakeClock(t0);
    FakeAuditLogger fakeLogger;
    AuditLog auditLog(fakeClock, fakeLogger);

    // Create tại t0
    expectTrue(
        auditLog.recordSuccess(
            Role::NVDH,
            "CREATE_BOOKING",
            "CORR-10",
            AuditActionKind::Create,
            {AffectedObjectChange("Booking", "BK-10", "", "status=ISSUED")}
        ),
        "recordSuccess Create"
    );

    // Update tại t0 + 5 phút
    fakeClock.advanceMinutes(5);
    const DateTime t1 = fakeClock.now();
    expectTrue(
        auditLog.recordSuccess(
            Role::NVDH,
            "ALLOCATE_CONTAINER",
            "CORR-11",
            AuditActionKind::Update,
            {AffectedObjectChange("Container", "CONT-10", "READY", "IN_USE")}
        ),
        "recordSuccess Update"
    );

    // Replace tại t0 + 1 giờ (mô phỏng phát hành Debit Note thay thế theo C-47)
    fakeClock.advanceHours(1);
    const DateTime t2 = fakeClock.now();
    expectTrue(
        auditLog.recordSuccess(
            Role::NVCT,
            "ISSUE_DEBIT_NOTE",
            "CORR-12",
            AuditActionKind::Replace,
            {
                AffectedObjectChange("DebitNote", "DN-OLD", "1000", ""),
                AffectedObjectChange("AdjustmentNote", "ADJ-1", "-100", ""),
                AffectedObjectChange("DebitNote", "DN-NEW", "", "900")
            }
        ),
        "recordSuccess Replace C-47"
    );

    // Delete tại t0 + 1 giờ 10 phút
    fakeClock.advanceMinutes(10);
    const DateTime t3 = fakeClock.now();
    expectTrue(
        auditLog.recordSuccess(
            Role::NVCT,
            "UNDO_DRAFT_DN",
            "CORR-13",
            AuditActionKind::Delete,
            {AffectedObjectChange("DebitNote", "DN-DRAFT", "500", "")}
        ),
        "recordSuccess Delete"
    );

    const auto all = auditLog.getAllEntries();
    expectEqual(all.size(), std::size_t{4}, "all entries count 4");
    expectEqual(all[0].timestamp(), t0, "entry 0 timestamp matches FakeClock t0");
    expectEqual(all[0].roleCode(), std::string("NVDH"), "entry 0 role NVDH");
    expectEqual(all[1].timestamp(), t1, "entry 1 timestamp matches FakeClock t1");
    expectEqual(all[2].timestamp(), t2, "entry 2 timestamp matches FakeClock t2");
    expectEqual(all[2].roleCode(), std::string("NVCT"), "entry 2 role NVCT");
    expectEqual(all[3].timestamp(), t3, "entry 3 timestamp matches FakeClock t3");

    expectEqual(auditLog.findByCorrelationId("CORR-12").size(), std::size_t{1}, "findByCorrelationId CORR-12");
    expectEqual(auditLog.findByObjectId("DN-OLD").size(), std::size_t{1}, "findByObjectId DN-OLD");
    expectEqual(auditLog.findByObjectId("CONT-10").size(), std::size_t{1}, "findByObjectId CONT-10");

    std::cout << "[GROUP] AuditLog valid (isolated with Fakes): done\n";
}

// Nhóm 2: Trường hợp biên (recordFailure bảo toàn rawRoleCode rỗng/sai và objectId không tồn tại)
void testAuditLogBoundaries() {
    FakeClock fakeClock(DateTime(2026, 12, 19, 22, 15, 0));
    FakeAuditLogger fakeLogger;
    AuditLog auditLog(fakeClock, fakeLogger);

    expectTrue(
        auditLog.recordFailure(
            "",
            "UNDO_LAST",
            "CORR-F1",
            {AffectedObjectChange("UndoStack", "UNKNOWN", "", "")},
            "Missing role code"
        ),
        "recordFailure empty roleCode"
    );
    expectTrue(
        auditLog.recordFailure(
            "ADMIN",
            "CANCEL_BOOKING",
            "CORR-F2",
            {AffectedObjectChange("Booking", "BK-404", "", "")},
            "Invalid role and booking not found"
        ),
        "recordFailure invalid roleCode + not found"
    );

    const auto all = auditLog.getAllEntries();
    expectEqual(all.size(), std::size_t{2}, "two failure entries stored");
    expectEqual(all[0].roleCode(), std::string(""), "empty rawRoleCode preserved");
    expectTrue(!all[0].succeeded(), "failure entry marked false");
    expectEqual(all[1].roleCode(), std::string("ADMIN"), "invalid rawRoleCode preserved");
    expectEqual(all[1].affectedObjects()[0].objectId(), std::string("BK-404"), "not-found objectId preserved");

    std::cout << "[GROUP] AuditLog boundaries: done\n";
}

// Nhóm 3: Cố tình vi phạm invariant và mô phỏng lỗi lưu trữ EC-17
void testAuditLogViolationsAndStorageError() {
    FakeClock fakeClock(DateTime(2026, 12, 19, 22, 30, 0));
    FakeAuditLogger fakeLogger;
    AuditLog auditLog(fakeClock, fakeLogger);

    expectThrowsInvalidArgument(
        [&]() {
            (void)auditLog.recordSuccess(
                Role::NVDH, "", "CORR-X", AuditActionKind::Create,
                {AffectedObjectChange("Booking", "BK-1", "", "v1")}
            );
        },
        "recordSuccess blank operationType rejected"
    );
    expectThrowsInvalidArgument(
        [&]() {
            (void)auditLog.recordSuccess(
                Role::NVDH, "CREATE", "CORR-X", AuditActionKind::Create,
                {AffectedObjectChange("Booking", "BK-1", "non-empty", "v1")}
            );
        },
        "recordSuccess Create non-empty before rejected"
    );
    expectThrowsInvalidArgument(
        [&]() {
            (void)auditLog.recordFailure(
                "NVDH", "UPDATE", "CORR-X",
                {AffectedObjectChange("Booking", "BK-1", "A", "A")},
                "   "
            );
        },
        "recordFailure blank rejectionReason rejected"
    );
    expectEqual(fakeLogger.entryCount(), std::size_t{0}, "no invalid entries appended");

    // EC-17: lỗi lưu trữ -> trả về false, không xác nhận thành công giả
    fakeLogger.setFailNextAppend(true);
    expectTrue(
        !auditLog.recordSuccess(
            Role::NVDH, "CREATE_BOOKING", "CORR-E1", AuditActionKind::Create,
            {AffectedObjectChange("Booking", "BK-E1", "", "ISSUED")}
        ),
        "EC-17 recordSuccess returns false on append failure"
    );
    expectEqual(fakeLogger.entryCount(), std::size_t{0}, "entryCount stays 0 after failed success-log");

    fakeLogger.setFailNextAppend(true);
    expectTrue(
        !auditLog.recordFailure(
            "NVDH", "CREATE_BOOKING", "CORR-E2",
            {AffectedObjectChange("Booking", "BK-E2", "", "")},
            "Rejected"
        ),
        "EC-17 recordFailure returns false on append failure"
    );
    expectEqual(fakeLogger.entryCount(), std::size_t{0}, "entryCount stays 0 after failed failure-log");

    std::cout << "[GROUP] AuditLog violations & EC-17: done\n";
}

} // namespace

int main() {
    std::cout << "=== Running AuditLogTest ===\n";
    testAuditLogValid();
    testAuditLogBoundaries();
    testAuditLogViolationsAndStorageError();
    std::cout << "=== SUMMARY: " << g_passed << " passed, " << g_failed << " failed ===\n";
    return g_failed == 0 ? 0 : 1;
}
