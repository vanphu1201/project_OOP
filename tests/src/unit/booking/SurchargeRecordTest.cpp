#include "domain/booking/SurchargeRecord.h"

#include <cstdlib>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <type_traits>

namespace {

using logistics::DateTime;
using logistics::Money;
using logistics::SurchargeRecord;
using logistics::SurchargeType;
using logistics::kSurchargeTypes;

static_assert(kSurchargeTypes.size() >= 2,
              "SurchargeRecordTest requires at least 2 entries in kSurchargeTypes");
static_assert(std::is_copy_constructible_v<SurchargeRecord>,
              "SurchargeRecord must be copy-constructible");
static_assert(std::is_copy_assignable_v<SurchargeRecord>,
              "SurchargeRecord must be copy-assignable");
static_assert(std::is_move_constructible_v<SurchargeRecord>,
              "SurchargeRecord must be move-constructible");
static_assert(std::is_move_assignable_v<SurchargeRecord>,
              "SurchargeRecord must be move-assignable");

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

void testValidConstructionAndDescriptionNormalization() {
    const SurchargeType type0 = kSurchargeTypes[0].type;
    const DateTime recordedAt(2026, 12, 19, 9, 30, 0);

    // Có mô tả.
    SurchargeRecord withDesc(type0, Money(250000), recordedAt, std::string("Port handling note"));
    check(withDesc.getSurchargeType() == type0, "surchargeType matches");
    check(withDesc.getAmount() == Money(250000), "amount matches");
    check(withDesc.getRecordedAt() == recordedAt, "recordedAt matches");
    check(withDesc.getDescription().has_value() &&
              *withDesc.getDescription() == "Port handling note",
          "description preserved");

    // Mô tả có khoảng trắng đầu/cuối -> được trim.
    SurchargeRecord trimmedDesc(type0, Money(1), recordedAt, std::string("  \t Extra note \r\n "));
    check(trimmedDesc.getAmount() == Money(1), "minimum positive amount accepted");
    check(trimmedDesc.getDescription().has_value() &&
              *trimmedDesc.getDescription() == "Extra note",
          "description trimmed");

    // Không truyền mô tả (mặc định std::nullopt).
    SurchargeRecord omittedDesc(type0, Money(1000), recordedAt);
    check(!omittedDesc.getDescription().has_value(), "omitted description is nullopt");

    // Truyền tường minh std::nullopt.
    SurchargeRecord explicitNullopt(type0, Money(1000), recordedAt, std::nullopt);
    check(!explicitNullopt.getDescription().has_value(), "explicit nullopt description preserved");

    // Mô tả chỉ toàn khoảng trắng -> chuẩn hóa thành std::nullopt.
    SurchargeRecord blankDesc(type0, Money(1000), recordedAt, std::string("   \t\n\r  "));
    check(!blankDesc.getDescription().has_value(), "whitespace-only description becomes nullopt");
}

void testInvalidConstruction() {
    const SurchargeType type0 = kSurchargeTypes[0].type;
    const DateTime recordedAt(2026, 12, 19, 9, 30, 0);

    // Từ chối amount == 0 (nhánh > Money(0) của SurchargeRecord) và số âm (chặn từ constructor Money) (C-04, C-24, EC-8).
    checkThrows<std::invalid_argument>(
        [&] { SurchargeRecord(type0, Money(0), recordedAt); },
        "zero amount rejected");
    checkThrows<std::invalid_argument>(
        [&] { SurchargeRecord(type0, Money(-1), recordedAt); },
        "negative amount -1 rejected");
    checkThrows<std::invalid_argument>(
        [&] { SurchargeRecord(type0, Money(-50000), recordedAt, std::string("note")); },
        "negative amount rejected");

    // Từ chối enum ép kiểu ngoài danh mục đóng.
    const auto invalidType = static_cast<SurchargeType>(99);
    checkThrows<std::invalid_argument>(
        [&] { SurchargeRecord(invalidType, Money(1000), recordedAt); },
        "out-of-range SurchargeType(99) rejected");
    const auto negativeType = static_cast<SurchargeType>(-1);
    checkThrows<std::invalid_argument>(
        [&] { SurchargeRecord(negativeType, Money(1000), recordedAt); },
        "out-of-range SurchargeType(-1) rejected");
}

void testValueEquality() {
    const SurchargeType type0 = kSurchargeTypes[0].type;
    const SurchargeType type1 = kSurchargeTypes[1].type;
    const DateTime t1(2026, 12, 19, 9, 30, 0);
    const DateTime t2(2026, 12, 19, 10, 0, 0);

    SurchargeRecord base(type0, Money(100000), t1, std::string("Note"));
    SurchargeRecord sameTrimmed(type0, Money(100000), t1, std::string("  Note  "));
    SurchargeRecord diffType(type1, Money(100000), t1, std::string("Note"));
    SurchargeRecord diffAmount(type0, Money(200000), t1, std::string("Note"));
    SurchargeRecord diffTime(type0, Money(100000), t2, std::string("Note"));
    SurchargeRecord diffDesc(type0, Money(100000), t1, std::string("Other note"));
    SurchargeRecord nullDescA(type0, Money(100000), t1, std::nullopt);
    SurchargeRecord nullDescB(type0, Money(100000), t1, std::string("   "));

    check(base == sameTrimmed, "equal records match after description trim");
    check(!(base != sameTrimmed), "operator!= consistent for equal records");
    check(nullDescA == nullDescB, "blank description equals explicit nullopt");
    check(base != diffType, "different surchargeType not equal");
    check(base != diffAmount, "different amount not equal");
    check(base != diffTime, "different recordedAt not equal");
    check(base != diffDesc, "different description not equal");
    check(base != nullDescA, "present description not equal to nullopt");
}

} // namespace

int main() {
    testValidConstructionAndDescriptionNormalization();
    testInvalidConstruction();
    testValueEquality();

    if (g_failedChecks != 0) {
        std::cerr << "SurchargeRecordTest failed with " << g_failedChecks << " error(s).\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
