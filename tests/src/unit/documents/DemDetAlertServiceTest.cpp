#include "domain/documents/DemDetAlertService.h"

#include "domain/booking/Booking.h"
#include "domain/booking/CargoItem.h"
#include "domain/booking/Shipment.h"
#include "domain/booking/ShipmentStatus.h"
#include "domain/common/DateTime.h"
#include "domain/documents/DemDetStatus.h"
#include "domain/fees/DemDetTier.h"
#include "domain/fees/Money.h"
#include "domain/fees/Tariff.h"
#include "domain/interfaces/IDataRepository.h"
#include "fakes/FakeClock.h"

#include <cstdlib>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using logistics::Booking;
using logistics::CargoItem;
using logistics::Container;
using logistics::Customer;
using logistics::CustomerOperation;
using logistics::DateTime;
using logistics::DebitNote;
using logistics::DemDetAlertReport;
using logistics::DemDetAlertService;
using logistics::DemDetStatus;
using logistics::DemDetTier;
using logistics::FakeClock;
using logistics::IDataRepository;
using logistics::Money;
using logistics::Shipment;
using logistics::ShipmentStatus;
using logistics::ShippingLine;
using logistics::ShippingRoute;
using logistics::Tariff;

static_assert(!std::is_copy_constructible_v<DemDetAlertService>,
              "DemDetAlertService must not be copy-constructible");
static_assert(!std::is_copy_assignable_v<DemDetAlertService>,
              "DemDetAlertService must not be copy-assignable");
static_assert(!std::is_move_constructible_v<DemDetAlertService>,
              "DemDetAlertService must not be move-constructible");
static_assert(!std::is_move_assignable_v<DemDetAlertService>,
              "DemDetAlertService must not be move-assignable");

int g_failedChecks = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << '\n';
        ++g_failedChecks;
    }
}

class InMemoryAlertRepo final : public IDataRepository {
public:
    std::map<std::string, Booking> bookings;
    std::map<std::string, Shipment> shipments;
    std::vector<Tariff> tariffs;

    void beginTransaction() override {}
    void commit() override {}
    void rollback() override {}
    bool isInTransaction() const noexcept override { return false; }

    Customer* findCustomerById(const std::string&) override { return nullptr; }
    const Customer* findCustomerById(const std::string&) const override { return nullptr; }
    bool existsCustomer(const std::string&) const override { return false; }
    std::vector<const Customer*> getAllCustomers() const override { return {}; }
    void saveCustomer(const Customer&) override {}

    Booking* findBookingById(const std::string& id) override {
        auto it = bookings.find(id);
        return (it == bookings.end()) ? nullptr : &it->second;
    }
    const Booking* findBookingById(const std::string& id) const override {
        auto it = bookings.find(id);
        return (it == bookings.end()) ? nullptr : &it->second;
    }
    bool existsBooking(const std::string& id) const override { return bookings.count(id) > 0; }
    std::vector<const Booking*> getAllBookings() const override {
        std::vector<const Booking*> out;
        for (const auto& kv : bookings) out.push_back(&kv.second);
        return out;
    }
    void saveBooking(const Booking& booking) override {
        bookings.insert_or_assign(booking.getBookingId(), booking);
    }

    Shipment* findShipmentById(const std::string& id) override {
        auto it = shipments.find(id);
        return (it == shipments.end()) ? nullptr : &it->second;
    }
    const Shipment* findShipmentById(const std::string& id) const override {
        auto it = shipments.find(id);
        return (it == shipments.end()) ? nullptr : &it->second;
    }
    bool existsShipment(const std::string& id) const override { return shipments.count(id) > 0; }
    std::vector<const Shipment*> getAllShipments() const override {
        std::vector<const Shipment*> out;
        for (const auto& kv : shipments) out.push_back(&kv.second);
        return out;
    }
    void saveShipment(const Shipment& shipment) override {
        shipments.insert_or_assign(shipment.getShipmentId(), shipment);
    }

    CustomerOperation* findCustomerOperationById(const std::string&) override { return nullptr; }
    const CustomerOperation* findCustomerOperationById(const std::string&) const override { return nullptr; }
    bool existsCustomerOperation(const std::string&) const override { return false; }
    std::vector<const CustomerOperation*> getAllCustomerOperations() const override { return {}; }
    void saveCustomerOperation(const CustomerOperation&) override {}

    Container* findContainerById(const std::string&) override { return nullptr; }
    const Container* findContainerById(const std::string&) const override { return nullptr; }
    bool existsContainer(const std::string&) const override { return false; }
    std::vector<const Container*> getAllContainers() const override { return {}; }
    void saveContainer(const Container&) override {}

    DebitNote* findDebitNoteById(const std::string&) override { return nullptr; }
    const DebitNote* findDebitNoteById(const std::string&) const override { return nullptr; }
    bool existsDebitNote(const std::string&) const override { return false; }
    std::vector<const DebitNote*> getAllDebitNotes() const override { return {}; }
    void addDebitNote(std::unique_ptr<DebitNote>) override {}
    bool removeDraftDebitNote(const std::string&) override { return false; }

    ShippingLine* findShippingLineById(const std::string&) override { return nullptr; }
    const ShippingLine* findShippingLineById(const std::string&) const override { return nullptr; }
    bool existsShippingLine(const std::string&) const override { return false; }
    std::vector<const ShippingLine*> getAllShippingLines() const override { return {}; }
    void saveShippingLine(const ShippingLine&) override {}

    ShippingRoute* findShippingRouteById(const std::string&) override { return nullptr; }
    const ShippingRoute* findShippingRouteById(const std::string&) const override { return nullptr; }
    bool existsShippingRoute(const std::string&) const override { return false; }
    std::vector<const ShippingRoute*> getAllShippingRoutes() const override { return {}; }
    void saveShippingRoute(const ShippingRoute&) override {}

    Tariff* findTariffById(const std::string&) override { return nullptr; }
    const Tariff* findTariffById(const std::string&) const override { return nullptr; }
    bool existsTariff(const std::string&) const override { return false; }
    std::vector<const Tariff*> getAllTariffs() const override {
        std::vector<const Tariff*> out;
        for (const auto& t : tariffs) out.push_back(&t);
        return out;
    }
    void saveTariff(const Tariff& tariff) override { tariffs.push_back(tariff); }
};

void addArrivedShipment(InMemoryAlertRepo& repo,
                        const std::string& id,
                        const std::string& lineId,
                        const std::string& routeId,
                        const std::string& containerId,
                        const DateTime& arrivedAt) {
    const DateTime createdAt = arrivedAt.addDays(-5);
    const DateTime cutOff = arrivedAt.addDays(-3);
    const DateTime departedAt = arrivedAt.addDays(-2);

    Booking booking(id, "CUST-01", lineId, routeId, createdAt, cutOff,
                    {CargoItem("Coffee", Money(100000))});
    Shipment shipment(id, lineId, routeId, createdAt);
    shipment.assignContainer(containerId);
    shipment.advanceStatus(ShipmentStatus::InTransit, departedAt);
    shipment.advanceStatus(ShipmentStatus::ArrivedAtPort, arrivedAt);

    repo.saveBooking(booking);
    repo.saveShipment(shipment);
}

Tariff makeFullTariff(const std::string& lineId,
                      const std::string& routeId,
                      int freeDemDays,
                      int freeDetDays) {
    return Tariff(
        lineId,
        routeId,
        DateTime(2026, 1, 1, 0, 0, 0),
        DateTime(2027, 1, 1, 0, 0, 0),
        Money(1000),
        freeDemDays,
        freeDetDays,
        {DemDetTier(1, std::nullopt, Money(50000))},
        {DemDetTier(1, std::nullopt, Money(60000))},
        {},
        {});
}

void testRoleAndThresholdValidation() {
    InMemoryAlertRepo repo;
    FakeClock clock(DateTime(2026, 12, 10, 12, 0, 0));
    DemDetAlertService service(repo, clock);

    const DemDetAlertReport invalidRole = service.scanAlerts("ADMIN", 3);
    check(invalidRole.isRejected(), "invalid role is rejected");

    const DemDetAlertReport wrongRole = service.scanAlerts("NVCT", 3);
    check(wrongRole.isRejected(), "NVCT role is rejected for YC4 scan");

    const DemDetAlertReport badThreshold = service.scanAlerts("NVDH", 0);
    check(badThreshold.isRejected(), "threshold < 1 is rejected");
}

void testNoArrivedShipmentsReturnsSuccessWithMessage() {
    InMemoryAlertRepo repo;
    FakeClock clock(DateTime(2026, 12, 10, 12, 0, 0));
    DemDetAlertService service(repo, clock);

    // Shipment chưa cập cảng phải bị bỏ qua.
    Shipment inTransit("SH-01", "LINE-1", "ROUTE-1", DateTime(2026, 12, 1, 8, 0, 0));
    inTransit.assignContainer("CONT-01");
    inTransit.advanceStatus(ShipmentStatus::InTransit, DateTime(2026, 12, 2, 8, 0, 0));
    repo.saveShipment(inTransit);

    const DemDetAlertReport report = service.scanAlerts("NVDH", 3);
    check(report.isSuccess(), "empty arrived scan succeeds");
    check(report.totalArrivedShipments() == 0, "non-arrived shipment excluded");
    check(report.alertItems().empty(), "no alerts");
    check(!report.message().empty(), "empty alert report has informative message");
}

void testOverdueExpiringSoonSafeAndSorting() {
    InMemoryAlertRepo repo;
    const DateTime now(2026, 12, 15, 10, 0, 0);
    FakeClock clock(now);
    DemDetAlertService service(repo, clock);

    // freeDEM = 5 ngày, freeDET = 7 ngày.
    repo.saveTariff(makeFullTariff("LINE-1", "ROUTE-1", 5, 7));

    // SH-SAFE: cập cảng 2026-12-13 10:00:01 -> DEM deadline 12-18 10:00:01 (còn 3 ngày + 1s => Safe với N=3).
    addArrivedShipment(repo, "SH-SAFE", "LINE-1", "ROUTE-1", "CONT-1",
                       DateTime(2026, 12, 13, 10, 0, 1));

    // SH-EXP: cập cảng 2026-12-12 10:00:00 -> DEM deadline 12-17 10:00:00 (còn đúng 2 ngày => ExpiringSoon).
    addArrivedShipment(repo, "SH-EXP", "LINE-1", "ROUTE-1", "CONT-2",
                       DateTime(2026, 12, 12, 10, 0, 0));

    // SH-OVR-1: cập cảng 2026-12-10 09:59:59 -> DEM deadline 12-15 09:59:59 (quá 1 giây => Overdue 1 ngày).
    addArrivedShipment(repo, "SH-OVR-1", "LINE-1", "ROUTE-1", "CONT-3",
                       DateTime(2026, 12, 10, 9, 59, 59));

    // SH-OVR-3: cập cảng 2026-12-07 10:00:00 -> DEM deadline 12-12 10:00:00 (quá 3 ngày), DET quá 1 ngày.
    addArrivedShipment(repo, "SH-OVR-3", "LINE-1", "ROUTE-1", "CONT-4",
                       DateTime(2026, 12, 7, 10, 0, 0));

    const DemDetAlertReport report = service.scanAlerts("NVDH", 3);
    check(report.isSuccess(), "scan succeeds");
    check(report.totalArrivedShipments() == 4, "4 arrived shipments counted");
    check(report.alertItems().size() == 3, "safe shipment excluded from alertItems");
    check(report.overdueCount() == 2, "2 overdue shipments");
    check(report.expiringSoonCount() == 1, "1 expiring soon shipment");

    check(report.alertItems()[0].shipmentId() == "SH-OVR-3", "highest overdue ranked first");
    check(report.alertItems()[0].demOverdueDays() == 3, "SH-OVR-3 DEM overdue 3 days");
    check(report.alertItems()[0].detOverdueDays() == 1, "SH-OVR-3 DET overdue 1 day");

    check(report.alertItems()[1].shipmentId() == "SH-OVR-1", "1-second overdue ranked second");
    check(report.alertItems()[1].demStatus() == DemDetStatus::Overdue, "1-second past deadline is Overdue");
    check(report.alertItems()[1].demOverdueDays() == 1, "1-second past deadline rounds up to 1 day");
    check(report.alertItems()[1].detStatus() == DemDetStatus::ExpiringSoon, "DET still ExpiringSoon");

    check(report.alertItems()[2].shipmentId() == "SH-EXP", "ExpiringSoon ranked after Overdue");
    check(report.alertItems()[2].demRemainingDays() == 2, "SH-EXP DEM remaining 2 days");
    check(report.alertItems()[2].detStatus() == DemDetStatus::Safe, "SH-EXP DET safe (4 days left)");
}

void testMissingTariffSeparated() {
    InMemoryAlertRepo repo;
    const DateTime now(2026, 12, 15, 10, 0, 0);
    FakeClock clock(now);
    DemDetAlertService service(repo, clock);

    // Biểu phí chỉ có DEM, thiếu DET.
    Tariff partialTariff(
        "LINE-2",
        "ROUTE-2",
        DateTime(2026, 1, 1, 0, 0, 0),
        DateTime(2027, 1, 1, 0, 0, 0),
        Money(1000),
        3,
        std::nullopt,
        {DemDetTier(1, std::nullopt, Money(50000))},
        {},
        {},
        {});
    repo.saveTariff(partialTariff);

    addArrivedShipment(repo, "SH-MISS-DET", "LINE-2", "ROUTE-2", "CONT-10",
                       DateTime(2026, 12, 10, 10, 0, 0));
    addArrivedShipment(repo, "SH-NO-TARIFF", "LINE-9", "ROUTE-9", "CONT-11",
                       DateTime(2026, 12, 10, 10, 0, 0));

    const DemDetAlertReport report = service.scanAlerts("NVDH", 3);
    check(report.isSuccess(), "scan with missing tariffs succeeds");
    check(report.totalArrivedShipments() == 2, "2 arrived shipments counted");
    check(report.alertItems().empty(), "missing tariff shipments do not fabricate alerts");
    check(report.missingTariffItems().size() == 2, "both missing tariff shipments reported");
}

} // namespace

int main() {
    testRoleAndThresholdValidation();
    testNoArrivedShipmentsReturnsSuccessWithMessage();
    testOverdueExpiringSoonSafeAndSorting();
    testMissingTariffSeparated();

    if (g_failedChecks != 0) {
        std::cerr << "DemDetAlertServiceTest failed with " << g_failedChecks << " error(s).\n";
        return EXIT_FAILURE;
    }
    std::cout << "DemDetAlertServiceTest passed.\n";
    return EXIT_SUCCESS;
}
