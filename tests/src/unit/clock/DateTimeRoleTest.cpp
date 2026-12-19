#include "domain/common/DateTime.h"
#include "domain/common/Role.h"

#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace {

using logistics::DateTime;
using logistics::Role;
using logistics::isValidRoleCode;
using logistics::parseRole;
using logistics::roleToString;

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

// Nhóm 1: Trường hợp hợp lệ
void testRoleValid() {
    const auto nvdh = parseRole("NVDH");
    const auto nvct = parseRole("NVCT");
    expectTrue(nvdh.has_value() && *nvdh == Role::NVDH, "parseRole NVDH");
    expectTrue(nvct.has_value() && *nvct == Role::NVCT, "parseRole NVCT");
    expectEqual(roleToString(Role::NVDH), std::string("NVDH"), "roleToString NVDH");
    expectEqual(roleToString(Role::NVCT), std::string("NVCT"), "roleToString NVCT");
    expectTrue(isValidRoleCode("NVDH"), "isValidRoleCode NVDH");
    expectTrue(isValidRoleCode("NVCT"), "isValidRoleCode NVCT");
    std::cout << "[GROUP] Role valid: done\n";
}

// Nhóm 2: Cố tình vi phạm Role
void testRoleViolations() {
    expectTrue(!parseRole("").has_value(), "parseRole empty");
    expectTrue(!parseRole("nvdh").has_value(), "parseRole lowercase nvdh");
    expectTrue(!parseRole("NVCT ").has_value(), "parseRole trailing space");
    expectTrue(!parseRole(" NVDH").has_value(), "parseRole leading space");
    expectTrue(!parseRole("ADMIN").has_value(), "parseRole unknown ADMIN");
    expectTrue(!isValidRoleCode("NVDH1"), "isValidRoleCode NVDH1");
    expectThrowsInvalidArgument(
        []() { (void)roleToString(static_cast<Role>(99)); },
        "roleToString invalid enum cast");
    std::cout << "[GROUP] Role violations: done\n";
}

// Nhóm 3: DateTime hợp lệ (khởi tạo, format, parse, epoch, cộng/trừ, so sánh, copy giá trị)
void testDateTimeValid() {
    const DateTime dt(2026, 12, 19, 14, 30, 45);
    expectEqual(dt.year(), 2026, "dt year");
    expectEqual(dt.month(), 12, "dt month");
    expectEqual(dt.day(), 19, "dt day");
    expectEqual(dt.hour(), 14, "dt hour");
    expectEqual(dt.minute(), 30, "dt minute");
    expectEqual(dt.second(), 45, "dt second");
    expectEqual(dt.toString(), std::string("2026-12-19 14:30:45"), "dt toString");
    expectEqual(dt.toDateString(), std::string("2026-12-19"), "dt toDateString");

    const DateTime parsedFull = DateTime::parse("2026-12-19 14:30:45");
    expectTrue(parsedFull == dt, "parse full matches dt");

    const DateTime parsedDateOnly = DateTime::parse("2026-12-19");
    expectEqual(parsedDateOnly.toString(), std::string("2026-12-19 00:00:00"), "parse date-only");

    // Round-trip qua epoch seconds
    const DateTime roundTrip = DateTime::fromEpochSeconds(dt.toEpochSeconds());
    expectTrue(roundTrip == dt, "fromEpochSeconds round-trip");

    // Ngữ nghĩa Value Object (Rule of Zero copy độc lập)
    const DateTime copyDt = dt;
    expectTrue(copyDt == dt, "copy equals original");
    const DateTime shifted = copyDt.addHours(2);
    expectTrue(copyDt == dt, "original unchanged after addHours");
    expectEqual(shifted.toString(), std::string("2026-12-19 16:30:45"), "addHours result");

    // Phép cộng thời gian
    expectEqual(dt.addSeconds(30).toString(), std::string("2026-12-19 14:31:15"), "addSeconds +30");
    expectEqual(dt.addMinutes(40).toString(), std::string("2026-12-19 15:10:45"), "addMinutes +40");
    expectEqual(dt.addDays(15).toString(), std::string("2027-01-03 14:30:45"), "addDays across year");

    // Hiệu số & 6 toán tử so sánh
    const DateTime later = dt.addDays(2).addSeconds(5);
    expectEqual(dt.secondsUntil(later), std::int64_t{2 * 86400 + 5}, "secondsUntil positive");
    expectEqual(dt.daysUntil(later), std::int64_t{2}, "daysUntil positive");
    expectEqual(dt.calendarDaysUntil(later), std::int64_t{2}, "calendarDaysUntil positive");

    expectTrue(dt == parsedFull, "operator==");
    expectTrue(dt != later, "operator!=");
    expectTrue(dt < later, "operator<");
    expectTrue(dt <= parsedFull && dt <= later, "operator<=");
    expectTrue(later > dt, "operator>");
    expectTrue(later >= dt && dt >= parsedFull, "operator>=");
    std::cout << "[GROUP] DateTime valid: done\n";
}

// Nhóm 4: Trường hợp biên (năm nhuận, không nhuận, giao thừa, mốc min/max, qua nửa đêm)
void testDateTimeBoundaries() {
    const DateTime minDt(1970, 1, 1, 0, 0, 0);
    expectEqual(minDt.toEpochSeconds(), std::int64_t{0}, "min epoch is 0");
    expectTrue(DateTime::fromEpochSeconds(0) == minDt, "fromEpochSeconds(0)");

    const DateTime maxDt(9999, 12, 31, 23, 59, 59);
    expectTrue(DateTime::fromEpochSeconds(maxDt.toEpochSeconds()) == maxDt, "max DateTime round-trip");

    expectTrue(DateTime::isLeapYear(2000), "2000 leap year");
    expectTrue(DateTime::isLeapYear(2024), "2024 leap year");
    expectTrue(!DateTime::isLeapYear(2026), "2026 non-leap year");
    expectTrue(!DateTime::isLeapYear(2100), "2100 non-leap year");
    expectEqual(DateTime::daysInMonth(2024, 2), 29, "Feb 2024 has 29 days");
    expectEqual(DateTime::daysInMonth(2100, 2), 28, "Feb 2100 has 28 days");

    const DateTime leapDay(2024, 2, 29, 12, 0, 0);
    expectEqual(leapDay.addDays(1).toString(), std::string("2024-03-01 12:00:00"), "2024-02-29 + 1 day");
    const DateTime nonLeapEndFeb(2026, 2, 28, 23, 59, 59);
    expectEqual(nonLeapEndFeb.addSeconds(1).toString(), std::string("2026-03-01 00:00:00"), "2026-02-28 23:59:59 + 1s");

    const DateTime newYearEve(2026, 12, 31, 23, 59, 59);
    const DateTime newYear = newYearEve.addSeconds(1);
    expectEqual(newYear.toString(), std::string("2027-01-01 00:00:00"), "year rollover +1s");
    expectEqual(newYear.addSeconds(-1).toString(), std::string("2026-12-31 23:59:59"), "year rollover -1s");

    // Hiệu số 0 và âm
    expectEqual(newYear.secondsUntil(newYear), std::int64_t{0}, "secondsUntil self is 0");
    expectEqual(newYear.secondsUntil(newYearEve), std::int64_t{-1}, "secondsUntil backward is -1");

    // Phân biệt daysUntil (tròn 24h) và calendarDaysUntil (theo ngày lịch)
    const DateTime beforeMidnight(2026, 1, 1, 23, 0, 0);
    const DateTime afterMidnight(2026, 1, 2, 1, 0, 0);
    expectEqual(beforeMidnight.daysUntil(afterMidnight), std::int64_t{0}, "daysUntil across midnight == 0");
    expectEqual(beforeMidnight.calendarDaysUntil(afterMidnight), std::int64_t{1}, "calendarDaysUntil across midnight == 1");
    std::cout << "[GROUP] DateTime boundaries: done\n";
}

// Nhóm 5: Cố tình vi phạm invariant DateTime
void testDateTimeViolations() {
    expectThrowsInvalidArgument([]() { (void)DateTime(1969, 12, 31); }, "year < 1970");
    expectThrowsInvalidArgument([]() { (void)DateTime(10000, 1, 1); }, "year > 9999");
    expectThrowsInvalidArgument([]() { (void)DateTime(2026, 0, 1); }, "month == 0");
    expectThrowsInvalidArgument([]() { (void)DateTime(2026, 13, 1); }, "month == 13");
    expectThrowsInvalidArgument([]() { (void)DateTime(2026, 1, 0); }, "day == 0");
    expectThrowsInvalidArgument([]() { (void)DateTime(2026, 1, 32); }, "day == 32");
    expectThrowsInvalidArgument([]() { (void)DateTime(2026, 2, 29); }, "2026-02-29 non-leap");
    expectThrowsInvalidArgument([]() { (void)DateTime(2100, 2, 29); }, "2100-02-29 non-leap");
    expectThrowsInvalidArgument([]() { (void)DateTime(2026, 4, 31); }, "2026-04-31 invalid");
    expectThrowsInvalidArgument([]() { (void)DateTime(2026, 1, 1, -1, 0, 0); }, "hour == -1");
    expectThrowsInvalidArgument([]() { (void)DateTime(2026, 1, 1, 24, 0, 0); }, "hour == 24");
    expectThrowsInvalidArgument([]() { (void)DateTime(2026, 1, 1, 0, 60, 0); }, "minute == 60");
    expectThrowsInvalidArgument([]() { (void)DateTime(2026, 1, 1, 0, 0, 60); }, "second == 60");
    expectThrowsInvalidArgument([]() { (void)DateTime::daysInMonth(2026, 0); }, "daysInMonth invalid");

    // Parse chuỗi sai định dạng
    expectThrowsInvalidArgument([]() { (void)DateTime::parse(""); }, "parse empty");
    expectThrowsInvalidArgument([]() { (void)DateTime::parse("2026/12/19 10:00:00"); }, "parse slash separator");
    expectThrowsInvalidArgument([]() { (void)DateTime::parse("2026-1-1 00:00:00"); }, "parse unpadded");
    expectThrowsInvalidArgument([]() { (void)DateTime::parse("2026-12-19 aa:00:00"); }, "parse non-digit hour");
    expectThrowsInvalidArgument([]() { (void)DateTime::parse("2026-12-19 10:00:00 "); }, "parse trailing space");
    expectThrowsInvalidArgument([]() { (void)DateTime::parse("2026-02-29 10:00:00"); }, "parse non-leap 02-29");
    expectThrowsInvalidArgument([]() { (void)DateTime::parse("2026-12-19T10:00:00"); }, "parse ISO 'T' rejected");

    // Tràn miền / tràn số nguyên khi tính toán
    const DateTime minDt(1970, 1, 1, 0, 0, 0);
    const DateTime maxDt(9999, 12, 31, 23, 59, 59);
    expectThrowsInvalidArgument([&]() { (void)minDt.addSeconds(-1); }, "underflow below minDt");
    expectThrowsInvalidArgument([&]() { (void)maxDt.addSeconds(1); }, "overflow above maxDt");
    expectThrowsInvalidArgument([&]() { (void)minDt.addSeconds(std::numeric_limits<std::int64_t>::max()); }, "addSeconds INT64_MAX");
    expectThrowsInvalidArgument([&]() { (void)minDt.addDays(std::numeric_limits<std::int64_t>::max()); }, "addDays INT64_MAX");
    expectThrowsInvalidArgument([]() { (void)DateTime::fromEpochSeconds(-1); }, "fromEpochSeconds negative");
    std::cout << "[GROUP] DateTime violations: done\n";
}

} // namespace

int main() {
    std::cout << "=== Running DateTimeRoleTest ===\n";
    testRoleValid();
    testRoleViolations();
    testDateTimeValid();
    testDateTimeBoundaries();
    testDateTimeViolations();
    std::cout << "=== SUMMARY: " << g_passed << " passed, " << g_failed << " failed ===\n";
    return g_failed == 0 ? 0 : 1;
}
