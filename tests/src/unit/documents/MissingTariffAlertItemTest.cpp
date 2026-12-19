#include "domain/common/DateTime.h"
#include "domain/documents/MissingTariffAlertItem.h"

#include <iostream>
#include <stdexcept>
#include <string>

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

void testMissingTariffAlertItem() {
    const DateTime arrived(2026, 5, 1, 9, 30, 0);
    MissingTariffAlertItem item(" SHP-001 ", "BK-001", "CUS-001", "CONT-001",
                                "LINE-01", "ROUTE-01", arrived, " Thiếu số ngày miễn phí DEM và DET ");

    check(item.shipmentId() == "SHP-001", "MissingTariff trims shipmentId");
    check(item.missingTariffDetail() == "Thiếu số ngày miễn phí DEM và DET", "MissingTariff trims detail");
    check(item.arrivedAt() == arrived, "MissingTariff preserves arrivedAt");

    MissingTariffAlertItem copy = item;
    check(copy == item, "MissingTariff value copy equality");
    check(!(copy != item), "MissingTariff != false for equal copy");

    checkThrowsInvalidArg([&]() {
        MissingTariffAlertItem("   ", "BK-1", "C-1", "CT-1", "L-1", "R-1", arrived, "Thiếu DEM");
    }, "MissingTariff rejects blank shipmentId");
    checkThrowsInvalidArg([&]() {
        MissingTariffAlertItem("S-1", "BK-1", "C-1", "CT-1", "L-1", "R-1", arrived, "\t\n ");
    }, "MissingTariff rejects blank missingTariffDetail");
}

} // namespace

int main() {
    testMissingTariffAlertItem();

    std::cout << "Passed: " << g_passed << ", Failed: " << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}
