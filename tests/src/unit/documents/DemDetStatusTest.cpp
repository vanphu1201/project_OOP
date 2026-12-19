#include "domain/documents/DemDetStatus.h"

#include <iostream>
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

template <typename Fn>
void checkThrowsInvalidArg(Fn&& fn, const std::string& name) {
    try {
        fn();
        ++g_failed;
        std::cerr << "[FAIL] Expected std::invalid_argument: " << name << "\n";
    } catch (const std::invalid_argument&) {
        ++g_passed;
    } catch (...) {
        ++g_failed;
        std::cerr << "[FAIL] Unexpected exception type: " << name << "\n";
    }
}

void testDemDetStatus() {
    static_assert(std::is_trivially_copyable_v<DemDetStatus>,
                  "DemDetStatus must be trivially copyable");

    check(isValidDemDetStatus(DemDetStatus::Safe), "Safe is valid");
    check(isValidDemDetStatus(DemDetStatus::ExpiringSoon), "ExpiringSoon is valid");
    check(isValidDemDetStatus(DemDetStatus::Overdue), "Overdue is valid");

    const auto invalidEnum = static_cast<DemDetStatus>(99);
    check(!isValidDemDetStatus(invalidEnum), "Out-of-range enum is invalid");

    check(demDetStatusPriority(DemDetStatus::Overdue) > demDetStatusPriority(DemDetStatus::ExpiringSoon),
          "Overdue priority > ExpiringSoon");
    check(demDetStatusPriority(DemDetStatus::ExpiringSoon) > demDetStatusPriority(DemDetStatus::Safe),
          "ExpiringSoon priority > Safe");
    check(hasHigherSeverity(DemDetStatus::Overdue, DemDetStatus::ExpiringSoon),
          "hasHigherSeverity Overdue > ExpiringSoon");
    check(!hasHigherSeverity(DemDetStatus::Safe, DemDetStatus::Safe),
          "hasHigherSeverity irreflexive");

    check(demDetStatusToString(DemDetStatus::Safe) == "SAFE", "Safe toString");
    check(demDetStatusToString(DemDetStatus::ExpiringSoon) == "EXPIRING_SOON", "ExpiringSoon toString");
    check(demDetStatusToString(DemDetStatus::Overdue) == "OVERDUE", "Overdue toString");
    check(demDetStatusToDisplayLabel(DemDetStatus::Safe) == "An toàn", "Safe label");
    check(demDetStatusToDisplayLabel(DemDetStatus::ExpiringSoon) == "Sắp hết hạn", "ExpiringSoon label");
    check(demDetStatusToDisplayLabel(DemDetStatus::Overdue) == "Đã quá hạn", "Overdue label");

    check(parseDemDetStatus("SAFE") == DemDetStatus::Safe, "parse SAFE");
    check(parseDemDetStatus("EXPIRING_SOON") == DemDetStatus::ExpiringSoon, "parse EXPIRING_SOON");
    check(parseDemDetStatus("OVERDUE") == DemDetStatus::Overdue, "parse OVERDUE");
    check(!parseDemDetStatus("overdue").has_value(), "parse case-sensitive reject");
    check(!parseDemDetStatus("").has_value(), "parse empty reject");

    checkThrowsInvalidArg([&]() { (void)demDetStatusPriority(invalidEnum); }, "priority rejects invalid enum");
    checkThrowsInvalidArg([&]() { (void)demDetStatusToString(invalidEnum); }, "toString rejects invalid enum");
    checkThrowsInvalidArg([&]() { (void)demDetStatusToDisplayLabel(invalidEnum); }, "displayLabel rejects invalid enum");
}

} // namespace

int main() {
    testDemDetStatus();

    std::cout << "Passed: " << g_passed << ", Failed: " << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}
