#include "domain/common/DateTime.h"
#include "domain/documents/AdjustmentNote.h"
#include "domain/fees/Money.h"

#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <type_traits>

using namespace logistics;

namespace {

int g_passed = 0;
int g_failed = 0;

void check(bool condition, const std::string& name) {
    if (condition) {
        ++g_passed;
    } else {
        ++g_failed;
        std::cerr << "[FAIL] " << name << "\n";
    }
}

template <typename Ex, typename Fn>
void checkThrows(Fn&& fn, const std::string& name) {
    try {
        fn();
        ++g_failed;
        std::cerr << "[FAIL] Expected exception: " << name << "\n";
    } catch (const Ex&) {
        ++g_passed;
    } catch (...) {
        ++g_failed;
        std::cerr << "[FAIL] Unexpected exception type: " << name << "\n";
    }
}

void testAdjustmentNote() {
    static_assert(std::is_copy_constructible_v<AdjustmentNote>,
                  "AdjustmentNote must be copy constructible");
    static_assert(std::is_move_constructible_v<AdjustmentNote>,
                  "AdjustmentNote must be move constructible");

    const DateTime t1(2026, 5, 10, 9, 0, 0);

    AdjustmentNote pos(" ADJ-001 ", " DN-001 ", " FREIGHT ", 500000, Money(2000000),
                       " Phụ thu tắc nghẽn cảng ", t1);
    check(pos.adjustmentId() == "ADJ-001", "Trims adjustmentId");
    check(pos.debitNoteId() == "DN-001", "Trims debitNoteId");
    check(pos.feeItemId() == "FREIGHT", "Trims feeItemId");
    check(pos.adjustmentAmount() == 500000, "Stores positive adjustmentAmount");
    check(pos.reason() == "Phụ thu tắc nghẽn cảng", "Trims reason");
    check(pos.createdAt() == t1, "Preserves createdAt");

    AdjustmentNote fullReduce("ADJ-002", "DN-001", "DEM", -1000000, Money(1000000),
                              "Miễn phí lưu bãi theo thỏa thuận", t1);
    check(fullReduce.adjustmentAmount() == -1000000, "Allows negative adjustment equal to original fee");

    AdjustmentNote sameIdDifferentData("ADJ-001", "DN-999", "DET", 100, Money(500),
                                       "Lý do khác", t1.addHours(1));
    check(pos == sameIdDifferentData, "Entity equality compares by adjustmentId");
    check(!(pos != sameIdDifferentData), "Entity != false when adjustmentId matches");
    check(pos != fullReduce, "Entity != true when adjustmentId differs");

    AdjustmentNote copy = pos;
    check(copy == pos && copy.adjustmentAmount() == pos.adjustmentAmount(), "Copy preserves value");

    checkThrows<std::invalid_argument>([&]() {
        AdjustmentNote("   ", "DN-001", "FREIGHT", 100, Money(1000), "Lý do", t1);
    }, "Rejects blank adjustmentId");
    checkThrows<std::invalid_argument>([&]() {
        AdjustmentNote("ADJ-1", "\t\n ", "FREIGHT", 100, Money(1000), "Lý do", t1);
    }, "Rejects blank debitNoteId");
    checkThrows<std::invalid_argument>([&]() {
        AdjustmentNote("ADJ-1", "DN-001", "", 100, Money(1000), "Lý do", t1);
    }, "Rejects blank feeItemId");
    checkThrows<std::invalid_argument>([&]() {
        AdjustmentNote("ADJ-1", "DN-001", "FREIGHT", 100, Money(1000), "  ", t1);
    }, "Rejects blank reason");

    checkThrows<std::invalid_argument>([&]() {
        AdjustmentNote("ADJ-0", "DN-001", "FREIGHT", 0, Money(1000), "Không đổi", t1);
    }, "Rejects zero adjustmentAmount");

    checkThrows<std::invalid_argument>([&]() {
        AdjustmentNote("ADJ-NEG", "DN-001", "FREIGHT", -1001, Money(1000), "Giảm quá mức", t1);
    }, "Rejects negative adjustment exceeding original fee");
    checkThrows<std::invalid_argument>([&]() {
        AdjustmentNote("ADJ-ZERO-FEE", "DN-001", "DEM", -1, Money(0), "Giảm khoản phí 0đ", t1);
    }, "Rejects negative adjustment on 0 original fee");

    checkThrows<std::invalid_argument>([&]() {
        AdjustmentNote("ADJ-MIN", "DN-001", "FREIGHT",
                       std::numeric_limits<std::int64_t>::min(),
                       Money(std::numeric_limits<std::int64_t>::max()),
                       "Biên INT64_MIN", t1);
    }, "Safely rejects INT64_MIN without signed overflow");

    checkThrows<std::overflow_error>([&]() {
        AdjustmentNote("ADJ-OVF", "DN-001", "FREIGHT",
                       100,
                       Money(std::numeric_limits<std::int64_t>::max() - 50),
                       "Tràn số dương", t1);
    }, "Rejects positive adjustment causing int64 overflow");
}

} // namespace

int main() {
    testAdjustmentNote();
    std::cout << "Passed: " << g_passed << ", Failed: " << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}
