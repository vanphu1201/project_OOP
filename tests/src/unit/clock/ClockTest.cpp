#include "domain/interfaces/IClock.h"
#include "fakes/FakeClock.h"
#include "infrastructure/clock/SimulatedClock.h"
#include "infrastructure/clock/SystemClock.h"

#include <iostream>
#include <stdexcept>
#include <string>

namespace {

using logistics::DateTime;
using logistics::FakeClock;
using logistics::IClock;
using logistics::SimulatedClock;
using logistics::SystemClock;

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

// Hàm kiểm chứng tính thay thế đa hình qua const IClock& (LSP — PDF Mục 6.2).
DateTime readViaInterface(const IClock& clock) {
    return clock.now();
}

// Nhóm 1: Trường hợp hợp lệ cho cả 3 hiện thực IClock
void testClockValid() {
    // SystemClock
    SystemClock sysClock;
    const DateTime t1 = readViaInterface(sysClock);
    const DateTime t2 = readViaInterface(sysClock);
    expectTrue(t1.year() >= 2024, "SystemClock year >= 2024");
    expectTrue(t2 >= t1, "SystemClock non-decreasing between two immediate reads");

    // SimulatedClock
    const DateTime start(2026, 12, 19, 10, 0, 0);
    SimulatedClock simClock(start);
    expectEqual(readViaInterface(simClock), start, "SimulatedClock initial via IClock");
    simClock.advanceSeconds(30);
    expectEqual(simClock.now(), DateTime(2026, 12, 19, 10, 0, 30), "SimulatedClock advanceSeconds");
    simClock.advanceMinutes(15);
    expectEqual(simClock.now(), DateTime(2026, 12, 19, 10, 15, 30), "SimulatedClock advanceMinutes");
    simClock.advanceHours(2);
    expectEqual(simClock.now(), DateTime(2026, 12, 19, 12, 15, 30), "SimulatedClock advanceHours");
    simClock.advanceDays(3);
    expectEqual(simClock.now(), DateTime(2026, 12, 22, 12, 15, 30), "SimulatedClock advanceDays");
    const DateTime target(2026, 12, 25, 8, 0, 0);
    simClock.advanceTo(target);
    expectEqual(readViaInterface(simClock), target, "SimulatedClock advanceTo later");

    // FakeClock (kiểm soát linh hoạt trong unit test, kể cả tua lùi)
    FakeClock fakeClock(start);
    expectEqual(readViaInterface(fakeClock), start, "FakeClock initial via IClock");
    fakeClock.advanceSeconds(45);
    expectEqual(fakeClock.now(), DateTime(2026, 12, 19, 10, 0, 45), "FakeClock advanceSeconds");
    fakeClock.advanceDays(1);
    expectEqual(fakeClock.now(), DateTime(2026, 12, 20, 10, 0, 45), "FakeClock advanceDays");
    fakeClock.advanceSeconds(-45);
    expectEqual(fakeClock.now(), DateTime(2026, 12, 20, 10, 0, 0), "FakeClock move backward in test");
    const DateTime custom(2025, 1, 1, 0, 0, 0);
    fakeClock.setNow(custom);
    expectEqual(readViaInterface(fakeClock), custom, "FakeClock setNow via IClock");

    std::cout << "[GROUP] Clock valid: done\n";
}

// Nhóm 2: Trường hợp biên
void testClockBoundaries() {
    const DateTime eve(2026, 12, 31, 23, 59, 59);
    SimulatedClock simClock(eve);

    simClock.advanceSeconds(0);
    simClock.advanceMinutes(0);
    simClock.advanceHours(0);
    simClock.advanceDays(0);
    simClock.advanceTo(eve);
    expectEqual(simClock.now(), eve, "SimulatedClock zero/same advance keeps exact time");

    simClock.advanceSeconds(1);
    expectEqual(simClock.now(), DateTime(2027, 1, 1, 0, 0, 0), "SimulatedClock year rollover +1s");

    std::cout << "[GROUP] Clock boundaries: done\n";
}

// Nhóm 3: Cố tình vi phạm cam kết của SimulatedClock (phải giữ nguyên thời điểm cũ)
void testSimulatedClockViolations() {
    const DateTime base(2026, 12, 19, 15, 0, 0);
    SimulatedClock simClock(base);

    expectThrowsInvalidArgument([&]() { simClock.advanceSeconds(-1); }, "advanceSeconds(-1)");
    expectEqual(simClock.now(), base, "now unchanged after negative seconds");

    expectThrowsInvalidArgument([&]() { simClock.advanceMinutes(-5); }, "advanceMinutes(-5)");
    expectEqual(simClock.now(), base, "now unchanged after negative minutes");

    expectThrowsInvalidArgument([&]() { simClock.advanceHours(-1); }, "advanceHours(-1)");
    expectEqual(simClock.now(), base, "now unchanged after negative hours");

    expectThrowsInvalidArgument([&]() { simClock.advanceDays(-1); }, "advanceDays(-1)");
    expectEqual(simClock.now(), base, "now unchanged after negative days");

    expectThrowsInvalidArgument(
        [&]() { simClock.advanceTo(base.addSeconds(-1)); },
        "advanceTo earlier time");
    expectEqual(simClock.now(), base, "now unchanged after earlier advanceTo");

    const DateTime maxDt(9999, 12, 31, 23, 59, 59);
    SimulatedClock nearMax(maxDt);
    expectThrowsInvalidArgument([&]() { nearMax.advanceSeconds(1); }, "advanceSeconds past maxDt");
    expectEqual(nearMax.now(), maxDt, "now unchanged after overflow past maxDt");

    std::cout << "[GROUP] SimulatedClock violations: done\n";
}

} // namespace

int main() {
    std::cout << "=== Running ClockTest ===\n";
    testClockValid();
    testClockBoundaries();
    testSimulatedClockViolations();
    std::cout << "=== SUMMARY: " << g_passed << " passed, " << g_failed << " failed ===\n";
    return g_failed == 0 ? 0 : 1;
}
