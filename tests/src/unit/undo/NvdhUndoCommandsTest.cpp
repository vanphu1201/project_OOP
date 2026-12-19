#include "domain/audit/AuditLog.h"
#include "domain/booking/Shipment.h"
#include "domain/documents/DebitNote.h"
#include "domain/fees/Money.h"
#include "domain/transport/Container.h"
#include "domain/undo/UndoService.h"
#include "domain/undo/commands/AllocateContainerCommand.h"
#include "domain/undo/commands/RecordSurchargeCommand.h"
#include "fakes/FakeAuditLogger.h"
#include "fakes/FakeClock.h"

#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using logistics::AllocateContainerCommand;
using logistics::AuditLog;
using logistics::Booking;
using logistics::Container;
using logistics::ContainerStatus;
using logistics::Customer;
using logistics::CustomerOperation;
using logistics::DateTime;
using logistics::DebitNote;
using logistics::DebitNoteFeeItem;
using logistics::FakeAuditLogger;
using logistics::FakeClock;
using logistics::IDataRepository;
using logistics::Money;
using logistics::RecordSurchargeCommand;
using logistics::Role;
using logistics::Shipment;
using logistics::ShipmentStatus;
using logistics::ShippingLine;
using logistics::ShippingRoute;
using logistics::SurchargeRecord;
using logistics::SurchargeType;
using logistics::Tariff;
using logistics::UndoResult;
using logistics::UndoService;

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

// Repository giả lập trong RAM hỗ trợ Shipment, Container, DebitNote và snapshot rollback.
class InMemoryUndoRepo final : public IDataRepository {
public:
    std::map<std::string, Shipment> shipments;
    std::map<std::string, Container> containers;
    std::map<std::string, std::unique_ptr<DebitNote>> debitNotes;

    int commitCount = 0;
    int rollbackCount = 0;
    bool inTransaction = false;

    void beginTransaction() override {
        inTransaction = true;
        shipmentBackup_ = shipments;
        containerBackup_ = containers;
    }

    void commit() override {
        ++commitCount;
        inTransaction = false;
        shipmentBackup_.clear();
        containerBackup_.clear();
    }

    void rollback() override {
        ++rollbackCount;
        shipments = shipmentBackup_;
        containers = containerBackup_;
        inTransaction = false;
        shipmentBackup_.clear();
        containerBackup_.clear();
    }

    bool isInTransaction() const noexcept override { return inTransaction; }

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

    Container* findContainerById(const std::string& id) override {
        auto it = containers.find(id);
        return (it == containers.end()) ? nullptr : &it->second;
    }
    const Container* findContainerById(const std::string& id) const override {
        auto it = containers.find(id);
        return (it == containers.end()) ? nullptr : &it->second;
    }
    bool existsContainer(const std::string& id) const override { return containers.count(id) > 0; }
    std::vector<const Container*> getAllContainers() const override {
        std::vector<const Container*> out;
        for (const auto& kv : containers) out.push_back(&kv.second);
        return out;
    }
    void saveContainer(const Container& container) override {
        containers.insert_or_assign(container.getContainerId(), container);
    }

    DebitNote* findDebitNoteById(const std::string& id) override {
        auto it = debitNotes.find(id);
        return (it == debitNotes.end()) ? nullptr : it->second.get();
    }
    const DebitNote* findDebitNoteById(const std::string& id) const override {
        auto it = debitNotes.find(id);
        return (it == debitNotes.end()) ? nullptr : it->second.get();
    }
    bool existsDebitNote(const std::string& id) const override { return debitNotes.count(id) > 0; }
    std::vector<const DebitNote*> getAllDebitNotes() const override {
        std::vector<const DebitNote*> out;
        for (const auto& kv : debitNotes) out.push_back(kv.second.get());
        return out;
    }
    void addDebitNote(std::unique_ptr<DebitNote> debitNote) override {
        const std::string id = debitNote->debitNoteId();
        debitNotes.insert_or_assign(id, std::move(debitNote));
    }
    bool removeDraftDebitNote(const std::string& id) override {
        return debitNotes.erase(id) > 0;
    }

    // Các phương thức Entity chưa dùng trong bài test NVDH Commands
    Customer* findCustomerById(const std::string&) override { return nullptr; }
    const Customer* findCustomerById(const std::string&) const override { return nullptr; }
    bool existsCustomer(const std::string&) const override { return false; }
    std::vector<const Customer*> getAllCustomers() const override { return {}; }
    void saveCustomer(const Customer&) override {}

    Booking* findBookingById(const std::string&) override { return nullptr; }
    const Booking* findBookingById(const std::string&) const override { return nullptr; }
    bool existsBooking(const std::string&) const override { return false; }
    std::vector<const Booking*> getAllBookings() const override { return {}; }
    void saveBooking(const Booking&) override {}

    CustomerOperation* findCustomerOperationById(const std::string&) override { return nullptr; }
    const CustomerOperation* findCustomerOperationById(const std::string&) const override { return nullptr; }
    bool existsCustomerOperation(const std::string&) const override { return false; }
    std::vector<const CustomerOperation*> getAllCustomerOperations() const override { return {}; }
    void saveCustomerOperation(const CustomerOperation&) override {}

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
    std::vector<const Tariff*> getAllTariffs() const override { return {}; }
    void saveTariff(const Tariff&) override {}

private:
    std::map<std::string, Shipment> shipmentBackup_;
    std::map<std::string, Container> containerBackup_;
};

void testRecordSurchargeCommand() {
    const DateTime t0(2026, 12, 20, 0, 30, 0);
    InMemoryUndoRepo repo;
    FakeClock clock(t0);
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    UndoService undoService(repo, auditLog);

    // Constructor validation
    expectThrowsInvalidArgument(
        [&]() { (void)RecordSurchargeCommand(repo, "   ", SurchargeType::THC); },
        "RecordSurchargeCommand blank shipmentId rejected");
    expectThrowsInvalidArgument(
        [&]() { (void)RecordSurchargeCommand(repo, "SH-1", static_cast<SurchargeType>(99)); },
        "RecordSurchargeCommand invalid SurchargeType rejected");

    // Hợp lệ: hoàn tác đúng phụ phí THC, giữ nguyên SealFee
    Shipment sh("SH-1", "LINE-1", "ROUTE-1", t0);
    sh.addSurcharge(SurchargeRecord(SurchargeType::THC, Money(1500000), t0.addMinutes(5)));
    sh.addSurcharge(SurchargeRecord(SurchargeType::SealFee, Money(200000), t0.addMinutes(10)));
    repo.saveShipment(sh);

    undoService.reserveCapacity(Role::NVDH);
    undoService.registerCommand(Role::NVDH, std::make_unique<RecordSurchargeCommand>(
        repo, "SH-1", SurchargeType::THC));
    const UndoResult ok = undoService.undoLast("NVDH", "CORR-RS-1");
    expectTrue(ok.succeeded(), "RecordSurchargeCommand undo succeeds");
    expectEqual(repo.findShipmentById("SH-1")->getSurcharges().size(), std::size_t{1}, "only THC removed");
    expectTrue(repo.findShipmentById("SH-1")->getSurcharges()[0].getSurchargeType() == SurchargeType::SealFee,
               "SealFee preserved");

    // Vi phạm 1: phụ phí không còn tồn tại
    RecordSurchargeCommand missingSurcharge(repo, "SH-1", SurchargeType::THC);
    expectTrue(!missingSurcharge.undo().succeeded(), "fails when surcharge already removed");

    // Vi phạm 2: Shipment không tồn tại (C-46)
    RecordSurchargeCommand missingShipment(repo, "SH-404", SurchargeType::THC);
    const UndoResult rMissing = missingShipment.undo();
    expectTrue(!rMissing.succeeded(), "fails when Shipment missing");
    expectEqual(rMissing.affectedObjects()[0].beforeValue(), std::string(""), "missing Shipment empty before");
    expectEqual(rMissing.affectedObjects()[0].afterValue(), std::string(""), "missing Shipment empty after");

    // Vi phạm 3: Shipment đã lập DebitNote
    repo.addDebitNote(std::make_unique<DebitNote>(
        "DN-1", "SH-1", t0.addHours(1),
        std::vector<DebitNoteFeeItem>{DebitNoteFeeItem("FEE-1", "Freight", Money(5000000))}
    ));
    RecordSurchargeCommand blockedByDn(repo, "SH-1", SurchargeType::SealFee);
    expectTrue(!blockedByDn.undo().succeeded(), "blocked when DebitNote exists for Shipment");
    expectEqual(repo.findShipmentById("SH-1")->getSurcharges().size(), std::size_t{1}, "SealFee unchanged");

    // Vi phạm 4: Shipment đã Cancelled
    Shipment cancelledSh("SH-CANCEL", "LINE-1", "ROUTE-1", t0);
    cancelledSh.addSurcharge(SurchargeRecord(SurchargeType::THC, Money(1000000), t0.addMinutes(2)));
    cancelledSh.cancel(Money(500000), t0.addMinutes(10));
    repo.saveShipment(cancelledSh);
    RecordSurchargeCommand cancelledCmd(repo, "SH-CANCEL", SurchargeType::THC);
    expectTrue(!cancelledCmd.undo().succeeded(), "blocked when Shipment is Cancelled");

    std::cout << "[GROUP] RecordSurchargeCommand tests: done\n";
}

void testAllocateContainerCommand() {
    const DateTime t0(2026, 12, 20, 0, 40, 0);
    InMemoryUndoRepo repo;
    FakeClock clock(t0);
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    UndoService undoService(repo, auditLog);

    // Constructor validation
    expectThrowsInvalidArgument(
        [&]() { (void)AllocateContainerCommand(repo, "", "CONT-1"); },
        "AllocateContainerCommand blank shipmentId rejected");
    expectThrowsInvalidArgument(
        [&]() { (void)AllocateContainerCommand(repo, "SH-1", "  "); },
        "AllocateContainerCommand blank containerId rejected");

    // Hợp lệ: hoàn tác phân bổ nguyên tử (gỡ khỏi Shipment + Container về Available, xóa route/shipmentId)
    Shipment sh("SH-2", "LINE-1", "ROUTE-1", t0);
    sh.assignContainer("CONT-1");
    Container cont("CONT-1", ContainerStatus::Available);
    cont.allocate("ROUTE-1", "SH-2");
    repo.saveShipment(sh);
    repo.saveContainer(cont);

    undoService.reserveCapacity(Role::NVDH);
    undoService.registerCommand(Role::NVDH, std::make_unique<AllocateContainerCommand>(
        repo, "SH-2", "CONT-1"));
    const UndoResult ok = undoService.undoLast("NVDH", "CORR-AC-1");
    expectTrue(ok.succeeded(), "AllocateContainerCommand undo succeeds");
    expectTrue(!repo.findShipmentById("SH-2")->getContainerId().has_value(), "Shipment container detached");
    expectTrue(repo.findContainerById("CONT-1")->isAvailable(), "Container released to Available");
    expectEqual(repo.findContainerById("CONT-1")->getShippingRouteId(), std::string(""), "Container route cleared");
    expectEqual(repo.findContainerById("CONT-1")->getShipmentId(), std::string(""), "Container shipmentId cleared");
    expectEqual(logger.entryCount(), std::size_t{1}, "AuditLog recorded atomic container undo");

    // Vi phạm 1: Container hoặc Shipment không tồn tại (C-46)
    AllocateContainerCommand missingCmd(repo, "SH-404", "CONT-404");
    expectTrue(!missingCmd.undo().succeeded(), "fails when both entities missing");

    // Vi phạm 2: Shipment đã chuyển sang InTransit
    Shipment transitSh("SH-3", "LINE-1", "ROUTE-1", t0);
    transitSh.assignContainer("CONT-2");
    transitSh.advanceStatus(ShipmentStatus::InTransit, t0.addHours(2));
    Container cont2("CONT-2", ContainerStatus::Available);
    cont2.allocate("ROUTE-1", "SH-3");
    repo.saveShipment(transitSh);
    repo.saveContainer(cont2);
    AllocateContainerCommand transitCmd(repo, "SH-3", "CONT-2");
    expectTrue(!transitCmd.undo().succeeded(), "blocked after Shipment left BookingIssued");
    expectTrue(repo.findContainerById("CONT-2")->isInUse(), "CONT-2 remains InUse");

    // Vi phạm 3: Liên kết hai chiều không khớp
    Shipment mismatchSh("SH-4", "LINE-1", "ROUTE-1", t0);
    mismatchSh.assignContainer("CONT-OTHER");
    Container cont3("CONT-3", ContainerStatus::Available);
    cont3.allocate("ROUTE-1", "SH-4");
    repo.saveShipment(mismatchSh);
    repo.saveContainer(cont3);
    AllocateContainerCommand mismatchCmd(repo, "SH-4", "CONT-3");
    expectTrue(!mismatchCmd.undo().succeeded(), "blocked when bidirectional link mismatches");

    std::cout << "[GROUP] AllocateContainerCommand tests: done\n";
}

} // namespace

int main() {
    std::cout << "=== Running NvdhUndoCommandsTest ===\n";
    testRecordSurchargeCommand();
    testAllocateContainerCommand();
    std::cout << "=== SUMMARY: " << g_passed << " passed, " << g_failed << " failed ===\n";
    return g_failed == 0 ? 0 : 1;
}
