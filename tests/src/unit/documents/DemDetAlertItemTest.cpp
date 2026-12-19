#include "domain/common/DateTime.h"
#include "domain/documents/DemDetAlertItem.h"
#include "domain/documents/DemDetStatus.h"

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

void testDemDetAlertItemInvariantsAndOrdering() {
    // EC5: đúng ngày hết hạn (remaining == 0, overdue == 0 -> ExpiringSoon)
    const auto ec5 = makeItem("SHP-EC5",
                              DemDetStatus::ExpiringSoon, 0, 0,
                              DemDetStatus::Safe, 4, 0);
    check(ec5.getAlertGroup() == DemDetStatus::ExpiringSoon, "EC5 belongs to ExpiringSoon group");
    check(ec5.minRemainingDays() == 0, "EC5 minRemainingDays == 0");
    check(ec5.maxOverdueDays() == 0, "EC5 maxOverdueDays == 0");

    // EC6: vừa vượt hạn ngày đầu tiên (overdue == 1, remaining == 0 -> Overdue)
    const auto ec6 = makeItem("SHP-EC6",
                              DemDetStatus::Overdue, 0, 1,
                              DemDetStatus::Safe, 5, 0);
    check(ec6.getAlertGroup() == DemDetStatus::Overdue, "EC6 belongs to Overdue group");
    check(ec6.maxOverdueDays() == 1, "EC6 maxOverdueDays == 1");

    // EC7: DEM quá hạn 2 ngày, DET còn 3 ngày miễn phí (Safe) -> nhóm Overdue, giữ độc lập DEM/DET
    const auto ec7 = makeItem("SHP-EC7",
                              DemDetStatus::Overdue, 0, 2,
                              DemDetStatus::Safe, 3, 0);
    check(ec7.getAlertGroup() == DemDetStatus::Overdue, "EC7 belongs to Overdue group");
    check(ec7.demStatus() == DemDetStatus::Overdue && ec7.demOverdueDays() == 2, "EC7 keeps DEM overdue=2");
    check(ec7.detStatus() == DemDetStatus::Safe && ec7.detRemainingDays() == 3, "EC7 keeps DET safe=3");

    // 0 ngày miễn phí: deadline == arrivedAt vẫn hợp lệ (khác với thiếu biểu phí)
    const DateTime arrived(2026, 5, 1, 8, 0, 0);
    const DemDetAlertItem zeroFree(
        "SHP-ZERO", "BK-Z", "CUS-Z", "CONT-Z", "LINE-Z", "ROUTE-Z",
        arrived,
        arrived, DemDetStatus::ExpiringSoon, 0, 0,
        arrived, DemDetStatus::ExpiringSoon, 0, 0);
    check(zeroFree.demFreeDeadline() == arrived, "0 free days allows deadline == arrivedAt");

    // Vi phạm bất biến: cả DEM và DET đều Safe -> từ chối (YC4 C6)
    checkThrowsInvalidArg([&]() {
        (void)makeItem("SHP-SAFE", DemDetStatus::Safe, 5, 0, DemDetStatus::Safe, 7, 0);
    }, "Rejects item when both DEM and DET are Safe");

    // Vi phạm bất biến trạng thái – số ngày
    checkThrowsInvalidArg([&]() {
        (void)makeItem("SHP-BAD1", DemDetStatus::Overdue, 0, 0, DemDetStatus::Safe, 3, 0);
    }, "Rejects Overdue with overdueDays == 0");
    checkThrowsInvalidArg([&]() {
        (void)makeItem("SHP-BAD2", DemDetStatus::Overdue, 1, 2, DemDetStatus::Safe, 3, 0);
    }, "Rejects Overdue with remainingDays != 0");
    checkThrowsInvalidArg([&]() {
        (void)makeItem("SHP-BAD3", DemDetStatus::ExpiringSoon, 1, 1, DemDetStatus::Safe, 3, 0);
    }, "Rejects ExpiringSoon with overdueDays != 0");
    checkThrowsInvalidArg([&]() {
        (void)makeItem("SHP-BAD4", DemDetStatus::ExpiringSoon, -1, 0, DemDetStatus::Safe, 3, 0);
    }, "Rejects ExpiringSoon with negative remainingDays");

    // Vi phạm bất biến: deadline trước arrivedAt & ép kiểu enum sai
    checkThrowsInvalidArg([&]() {
        DemDetAlertItem("SHP-BAD5", "BK-1", "C-1", "CT-1", "L-1", "R-1",
                        arrived,
                        arrived.addSeconds(-1), DemDetStatus::Overdue, 0, 1,
                        arrived.addDays(2), DemDetStatus::Safe, 2, 0);
    }, "Rejects demFreeDeadline preceding arrivedAt");
    checkThrowsInvalidArg([&]() {
        (void)makeItem("SHP-BAD6", static_cast<DemDetStatus>(7), 0, 0, DemDetStatus::ExpiringSoon, 1, 0);
    }, "Rejects invalid DemDetStatus cast");

    // Kiểm tra strict weak ordering trên bộ phần tử đa dạng (gồm cả hòa điểm -> tie-break theo shipmentId)
    std::vector<DemDetAlertItem> items = {
        makeItem("SHP-05", DemDetStatus::ExpiringSoon, 2, 0, DemDetStatus::Safe, 6, 0),
        makeItem("SHP-02", DemDetStatus::Overdue, 0, 3, DemDetStatus::Overdue, 0, 1),
        makeItem("SHP-01", DemDetStatus::Overdue, 0, 3, DemDetStatus::Safe, 4, 0),
        makeItem("SHP-04", DemDetStatus::ExpiringSoon, 0, 0, DemDetStatus::ExpiringSoon, 1, 0),
        makeItem("SHP-03", DemDetStatus::Overdue, 0, 1, DemDetStatus::ExpiringSoon, 0, 0),
        makeItem("SHP-06", DemDetStatus::Safe, 5, 0, DemDetStatus::ExpiringSoon, 2, 0)
    };

    for (std::size_t i = 0; i < items.size(); ++i) {
        check(!items[i].hasHigherPriorityThan(items[i]), "Strict weak ordering: irreflexive");
        for (std::size_t j = 0; j < items.size(); ++j) {
            if (items[i].hasHigherPriorityThan(items[j])) {
                check(!items[j].hasHigherPriorityThan(items[i]), "Strict weak ordering: asymmetric");
            }
            for (std::size_t k = 0; k < items.size(); ++k) {
                if (items[i].hasHigherPriorityThan(items[j]) && items[j].hasHigherPriorityThan(items[k])) {
                    check(items[i].hasHigherPriorityThan(items[k]), "Strict weak ordering: transitive");
                }
            }
        }
    }
}

} // namespace

int main() {
    testDemDetAlertItemInvariantsAndOrdering();

    std::cout << "Passed: " << g_passed << ", Failed: " << g_failed << "\n";
    return (g_failed == 0) ? 0 : 1;
}
