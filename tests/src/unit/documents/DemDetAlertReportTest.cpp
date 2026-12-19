#include "domain/common/DateTime.h"
#include "domain/documents/DemDetAlertItem.h"
#include "domain/documents/DemDetAlertReport.h"
#include "domain/documents/DemDetStatus.h"
#include "domain/documents/MissingTariffAlertItem.h"

#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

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

DemDetAlertItem makeItem(const std::string& shpId,
                         DemDetStatus demSt, int demRem, int demOver,
                         DemDetStatus detSt, int detRem, int detOver) {
    const DateTime arrived(2026, 5, 1, 8, 0, 0);
    return DemDetAlertItem(
        shpId,
        "BK-" + shpId,
        "CUS-01",
        "CONT-01",
        "LINE-MAERSK",
        "ROUTE-VN-US",
        arrived,
        arrived.addDays(5),
        demSt, demRem, demOver,
        arrived.addDays(7),
        detSt, detRem, detOver);
}

void testDemDetAlertReport() {
    const DateTime now(2026, 5, 10, 12, 0, 0);

    // 1. Nhánh thành công: tự động sắp xếp và tự đếm khớp
    std::vector<DemDetAlertItem> unsorted = {
        makeItem("SHP-B", DemDetStatus::ExpiringSoon, 2, 0, DemDetStatus::Safe, 5, 0),
        makeItem("SHP-D", DemDetStatus::Overdue, 0, 1, DemDetStatus::Safe, 4, 0),
        makeItem("SHP-C", DemDetStatus::Overdue, 0, 4, DemDetStatus::Overdue, 0, 2),
        makeItem("SHP-A", DemDetStatus::ExpiringSoon, 0, 0, DemDetStatus::Safe, 3, 0),
        makeItem("SHP-E", DemDetStatus::Overdue, 0, 4, DemDetStatus::Safe, 2, 0)
    };
    std::vector<MissingTariffAlertItem> missing = {
        MissingTariffAlertItem("SHP-M1", "BK-M1", "CUS-1", "CONT-M1", "LINE-2", "ROUTE-2",
                               DateTime(2026, 5, 8, 8, 0, 0), "Thiếu số ngày miễn phí DET")
    };

    const auto report = DemDetAlertReport::createSuccess(now, 2, 10, unsorted, missing, "Quét thành công");
    check(report.isSuccess() && !report.isRejected(), "Success report flags");
    check(report.warningThresholdDays() == 2, "Success report threshold N=2");
    check(report.totalArrivedShipments() == 10, "Success report totalArrived=10");
    check(report.overdueCount() == 3, "Success report auto-counts overdue=3");
    check(report.expiringSoonCount() == 2, "Success report auto-counts expiringSoon=2");
    check(report.missingTariffItems().size() == 1, "Success report preserves missingTariffItems");

    // Thứ tự kỳ vọng: SHP-C (Overdue 4) -> SHP-E (Overdue 4, tie-break) -> SHP-D (Overdue 1)
    // -> SHP-A (ExpiringSoon 0) -> SHP-B (ExpiringSoon 2)
    check(report.alertItems().size() == 5, "Success report has 5 sorted items");
    check(report.alertItems()[0].shipmentId() == "SHP-C", "Order[0] == SHP-C");
    check(report.alertItems()[1].shipmentId() == "SHP-E", "Order[1] == SHP-E");
    check(report.alertItems()[2].shipmentId() == "SHP-D", "Order[2] == SHP-D");
    check(report.alertItems()[3].shipmentId() == "SHP-A", "Order[3] == SHP-A");
    check(report.alertItems()[4].shipmentId() == "SHP-B", "Order[4] == SHP-B");

    // 2. EC1: Không có cảnh báo -> bắt buộc có thông báo phản hồi rõ ràng
    const auto emptyOk = DemDetAlertReport::createSuccess(
        now, 2, 3, {}, {}, "Không có lô hàng nào sắp quá hạn hoặc đã quá hạn miễn phí DEM/DET.");
    check(emptyOk.isSuccess(), "Empty success report valid with message");
    check(emptyOk.overdueCount() == 0 && emptyOk.expiringSoonCount() == 0, "Empty report counts == 0");

    checkThrowsInvalidArg([&]() {
        (void)DemDetAlertReport::createSuccess(now, 2, 3, {}, {}, "   ");
    }, "Empty alertItems without message rejected (EC1)");

    // 3. Vi phạm tổng số arrived hoặc ngưỡng N <= 0
    checkThrowsInvalidArg([&]() {
        (void)DemDetAlertReport::createSuccess(now, 0, 5, {}, {}, "msg");
    }, "threshold N == 0 rejected");
    checkThrowsInvalidArg([&]() {
        (void)DemDetAlertReport::createSuccess(now, -2, 5, {}, {}, "msg");
    }, "threshold N < 0 rejected");
    checkThrowsInvalidArg([&]() {
        (void)DemDetAlertReport::createSuccess(now, 2, 5, unsorted, missing, "msg");
    }, "totalArrived < alertItems + missingTariff rejected");

    // 4. EC9: Nhánh bị từ chối
    const auto rejected = DemDetAlertReport::createRejected(now, "Vai trò không hợp lệ.");
    check(rejected.isRejected() && !rejected.isSuccess(), "Rejected report flags");
    check(rejected.warningThresholdDays() == 0, "Rejected threshold == 0");
    check(rejected.totalArrivedShipments() == 0 && rejected.overdueCount() == 0 && rejected.expiringSoonCount() == 0,
          "Rejected counts all 0");
    check(rejected.alertItems().empty() && rejected.missingTariffItems().empty(),
          "Rejected lists all empty");
    check(rejected.message() == "Vai trò không hợp lệ.", "Rejected keeps reason");

    checkThrowsInvalidArg([&]() {
        (void)DemDetAlertReport::createRejected(now, "   ");
    }, "Rejected with blank reason throws");

    // 5. Value copy semantics
    DemDetAlertReport reportCopy = report;
    check(reportCopy == report, "Report copy equality");
}

} // namespace

int main() {
    testDemDetAlertReport();

    std::cout << "Passed: " << g_passed << ", Failed: " << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}
