#include "domain/audit/AuditLogEntry.h"

#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using logistics::AffectedObjectChange;
using logistics::AuditActionKind;
using logistics::AuditLogEntry;
using logistics::DateTime;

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

// Nhóm 1: Trường hợp hợp lệ (Create, Update, Delete, Replace đa đối tượng C-47, Reject, Value Object)
void testAuditLogEntryValid() {
    const DateTime ts(2026, 12, 19, 21, 30, 0);

    // Create thành công: before rỗng, after không rỗng (C-45)
    const AuditLogEntry createEntry(
        "NVDH",
        ts,
        "CREATE_BOOKING",
        "CORR-001",
        AuditActionKind::Create,
        {AffectedObjectChange("Booking", "BK-001", "", "status=ISSUED")},
        true
    );
    expectEqual(createEntry.roleCode(), std::string("NVDH"), "create roleCode");
    expectEqual(createEntry.timestamp(), ts, "create timestamp");
    expectEqual(createEntry.operationType(), std::string("CREATE_BOOKING"), "create operationType");
    expectEqual(createEntry.correlationId(), std::string("CORR-001"), "create correlationId");
    expectTrue(createEntry.actionKind() == AuditActionKind::Create, "create actionKind");
    expectEqual(createEntry.affectedObjects().size(), std::size_t{1}, "create affected size");
    expectTrue(createEntry.succeeded(), "create succeeded");
    expectEqual(createEntry.rejectionReason(), std::string(""), "create empty rejectionReason");

    // Update thành công
    const AuditLogEntry updateEntry(
        "NVDH",
        ts,
        "ALLOCATE_CONTAINER",
        "CORR-002",
        AuditActionKind::Update,
        {
            AffectedObjectChange("Shipment", "SH-001", "container=", "container=CONT-01"),
            AffectedObjectChange("Container", "CONT-01", "status=READY", "status=IN_USE")
        },
        true
    );
    expectEqual(updateEntry.affectedObjects().size(), std::size_t{2}, "update 2 linked objects");

    // Delete thành công: after rỗng (D3 P1)
    const AuditLogEntry deleteEntry(
        "NVCT",
        ts,
        "UNDO_DRAFT_DEBIT_NOTE",
        "CORR-003",
        AuditActionKind::Delete,
        {AffectedObjectChange("DebitNote", "DN-DRAFT-1", "total=5000000", "")},
        true
    );
    expectTrue(deleteEntry.actionKind() == AuditActionKind::Delete, "delete actionKind");
    expectEqual(deleteEntry.affectedObjects()[0].afterValue(), std::string(""), "delete after empty");

    // Replace thành công: phát hành Debit Note mới thay thế Debit Note cũ và AdjustmentNote (C-47)
    const AuditLogEntry replaceEntry(
        "NVCT",
        ts,
        "ISSUE_DEBIT_NOTE",
        "CORR-004",
        AuditActionKind::Replace,
        {
            AffectedObjectChange("DebitNote", "DN-OLD-1", "total=10000000", ""),
            AffectedObjectChange("AdjustmentNote", "ADJ-1", "delta=-500000", ""),
            AffectedObjectChange("DebitNote", "DN-NEW-1", "", "total=9500000,status=ISSUED")
        },
        true
    );
    expectEqual(replaceEntry.affectedObjects().size(), std::size_t{3}, "replace preserves C-47 trace");

    // Reject có lý do và before == after
    const AuditLogEntry rejectEntry(
        "NVDH",
        ts,
        "CANCEL_BOOKING",
        "CORR-005",
        AuditActionKind::Reject,
        {AffectedObjectChange("Booking", "BK-001", "status=ISSUED", "status=ISSUED")},
        false,
        "Shipment already departed"
    );
    expectTrue(!rejectEntry.succeeded(), "reject succeeded false");
    expectEqual(rejectEntry.rejectionReason(), std::string("Shipment already departed"), "reject reason");

    // Rule of Zero copy & so sánh giá trị
    const AuditLogEntry copyEntry = createEntry;
    expectTrue(copyEntry == createEntry, "copy equals original");
    expectTrue(copyEntry != updateEntry, "different entries not equal");
    expectTrue(AffectedObjectChange("Booking", "BK-1", "", "A") !=
               AffectedObjectChange("Booking", "BK-1", "", "B"), "change value inequality");

    std::cout << "[GROUP] AuditLogEntry valid: done\n";
}

// Nhóm 2: Trường hợp biên (mã vai trò sai/rỗng khi từ chối, đối tượng không tồn tại theo C-46)
void testAuditLogEntryBoundaries() {
    const DateTime ts(2026, 12, 19, 21, 35, 0);

    // EC3 YCTC5 & C-44: bảo toàn chuỗi vai trò rỗng khi thao tác bị từ chối
    const AuditLogEntry emptyRoleReject(
        "",
        ts,
        "UNDO_LAST",
        "CORR-B01",
        AuditActionKind::Reject,
        {AffectedObjectChange("UndoStack", "UNKNOWN", "", "")},
        false,
        "Missing role code"
    );
    expectEqual(emptyRoleReject.roleCode(), std::string(""), "empty roleCode preserved on failure");

    // Bảo toàn mã vai trò không hợp lệ
    const AuditLogEntry invalidRoleReject(
        "ADMIN",
        ts,
        "UNDO_LAST",
        "CORR-B02",
        AuditActionKind::Reject,
        {AffectedObjectChange("UndoStack", "ADMIN", "", "")},
        false,
        "Invalid role code"
    );
    expectEqual(invalidRoleReject.roleCode(), std::string("ADMIN"), "invalid roleCode preserved on failure");

    // C-46: đối tượng không tồn tại -> lưu objectId yêu cầu, before & after cùng rỗng
    const AuditLogEntry notFoundEntry(
        "NVDH",
        ts,
        "ALLOCATE_CONTAINER",
        "CORR-B03",
        AuditActionKind::Update,
        {AffectedObjectChange("Container", "CONT-999", "", "")},
        false,
        "Container not found"
    );
    expectEqual(notFoundEntry.affectedObjects()[0].objectId(), std::string("CONT-999"), "not-found id preserved");
    expectEqual(notFoundEntry.affectedObjects()[0].beforeValue(), std::string(""), "not-found before empty");
    expectEqual(notFoundEntry.affectedObjects()[0].afterValue(), std::string(""), "not-found after empty");

    std::cout << "[GROUP] AuditLogEntry boundaries: done\n";
}

// Nhóm 3: Cố tình vi phạm các bất biến P1 của AffectedObjectChange và AuditLogEntry
void testAuditLogEntryViolations() {
    const DateTime ts(2026, 12, 19, 21, 40, 0);
    const AffectedObjectChange validChange("Booking", "BK-001", "", "status=ISSUED");

    // AffectedObjectChange
    expectThrowsInvalidArgument(
        []() { (void)AffectedObjectChange("", "BK-001", "", "x"); },
        "empty objectType");
    expectThrowsInvalidArgument(
        []() { (void)AffectedObjectChange("   ", "BK-001", "", "x"); },
        "whitespace objectType");
    expectThrowsInvalidArgument(
        []() { (void)AffectedObjectChange("Booking", "", "", "x"); },
        "empty objectId");
    expectThrowsInvalidArgument(
        []() { (void)AffectedObjectChange("Booking", "\t  ", "", "x"); },
        "whitespace objectId");

    // Các trường định danh/mô tả của AuditLogEntry
    expectThrowsInvalidArgument(
        [&]() {
            (void)AuditLogEntry("NVDH", ts, "", "CORR-1", AuditActionKind::Create, {validChange}, true);
        },
        "blank operationType");
    expectThrowsInvalidArgument(
        [&]() {
            (void)AuditLogEntry("NVDH", ts, "CREATE", "  ", AuditActionKind::Create, {validChange}, true);
        },
        "blank correlationId");
    expectThrowsInvalidArgument(
        [&]() {
            (void)AuditLogEntry("NVDH", ts, "CREATE", "CORR-1", AuditActionKind::Create, {}, true);
        },
        "empty affectedObjects");

    // Vi phạm khi succeeded == true
    expectThrowsInvalidArgument(
        [&]() {
            (void)AuditLogEntry("ADMIN", ts, "CREATE", "CORR-1", AuditActionKind::Create, {validChange}, true);
        },
        "succeeded with invalid roleCode");
    expectThrowsInvalidArgument(
        [&]() {
            (void)AuditLogEntry("NVDH", ts, "CREATE", "CORR-1", AuditActionKind::Create, {validChange}, true, "should be empty");
        },
        "succeeded with non-empty rejectionReason");
    expectThrowsInvalidArgument(
        [&]() {
            (void)AuditLogEntry("NVDH", ts, "OP", "CORR-1", AuditActionKind::Reject, {validChange}, true);
        },
        "succeeded with Reject actionKind");
    expectThrowsInvalidArgument(
        [&]() {
            (void)AuditLogEntry("NVDH", ts, "CREATE", "CORR-1", AuditActionKind::Create,
                                {AffectedObjectChange("Booking", "BK-1", "old", "new")}, true);
        },
        "Create succeeded with non-empty beforeValue (C-45)");
    expectThrowsInvalidArgument(
        [&]() {
            (void)AuditLogEntry("NVDH", ts, "CREATE", "CORR-1", AuditActionKind::Create,
                                {AffectedObjectChange("Booking", "BK-1", "", "")}, true);
        },
        "Create succeeded with empty afterValue (C-45)");
    expectThrowsInvalidArgument(
        [&]() {
            (void)AuditLogEntry("NVCT", ts, "DELETE", "CORR-1", AuditActionKind::Delete,
                                {AffectedObjectChange("DebitNote", "DN-1", "old", "still-here")}, true);
        },
        "Delete succeeded with non-empty afterValue");

    // Vi phạm khi succeeded == false
    expectThrowsInvalidArgument(
        [&]() {
            (void)AuditLogEntry("NVDH", ts, "UPDATE", "CORR-1", AuditActionKind::Reject,
                                {AffectedObjectChange("Booking", "BK-1", "A", "A")}, false, "");
        },
        "failed with empty rejectionReason (C-44)");
    expectThrowsInvalidArgument(
        [&]() {
            (void)AuditLogEntry("NVDH", ts, "UPDATE", "CORR-1", AuditActionKind::Reject,
                                {AffectedObjectChange("Booking", "BK-1", "A", "A")}, false, "   ");
        },
        "failed with whitespace rejectionReason (C-44)");
    expectThrowsInvalidArgument(
        [&]() {
            (void)AuditLogEntry("NVDH", ts, "UPDATE", "CORR-1", AuditActionKind::Reject,
                                {AffectedObjectChange("Booking", "BK-1", "A", "B")}, false, "Rejected");
        },
        "failed with mutated before/after values (C-46)");

    std::cout << "[GROUP] AuditLogEntry violations: done\n";
}

} // namespace

int main() {
    std::cout << "=== Running AuditLogEntryTest ===\n";
    testAuditLogEntryValid();
    testAuditLogEntryBoundaries();
    testAuditLogEntryViolations();
    std::cout << "=== SUMMARY: " << g_passed << " passed, " << g_failed << " failed ===\n";
    return g_failed == 0 ? 0 : 1;
}
