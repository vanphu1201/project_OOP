#include "domain/documents/DebitNoteService.h"

#include "domain/audit/AuditLog.h"
#include "domain/booking/Booking.h"
#include "domain/booking/CargoItem.h"
#include "domain/booking/Shipment.h"
#include "domain/booking/ShipmentStatus.h"
#include "domain/booking/SurchargeRecord.h"
#include "domain/booking/SurchargeType.h"
#include "domain/common/DateTime.h"
#include "domain/common/Role.h"
#include "domain/documents/AdjustmentNote.h"
#include "domain/documents/DebitNote.h"
#include "domain/fees/DemDetTier.h"
#include "domain/fees/IFeeCalculator.h"
#include "domain/fees/Money.h"
#include "domain/fees/Tariff.h"
#include "domain/interfaces/IDataRepository.h"
#include "domain/transport/ShippingRoute.h"
#include "domain/undo/UndoResult.h"
#include "domain/undo/UndoService.h"
#include "fakes/FakeAuditLogger.h"
#include "fakes/FakeClock.h"

#include <cstdlib>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using logistics::AdjustmentNote;
using logistics::AuditActionKind;
using logistics::AuditLog;
using logistics::Booking;
using logistics::CargoItem;
using logistics::Container;
using logistics::Customer;
using logistics::CustomerOperation;
using logistics::DateTime;
using logistics::DebitNote;
using logistics::DebitNoteFeeItem;
using logistics::DebitNoteOperationResult;
using logistics::DebitNoteService;
using logistics::DebitNoteStatus;
using logistics::DemDetTier;
using logistics::FakeAuditLogger;
using logistics::FakeClock;
using logistics::FeeCalculationContext;
using logistics::FeeType;
using logistics::IDataRepository;
using logistics::IFeeCalculator;
using logistics::Money;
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

static_assert(!std::is_copy_constructible_v<DebitNoteService>,
              "DebitNoteService must not be copy-constructible");
static_assert(!std::is_copy_assignable_v<DebitNoteService>,
              "DebitNoteService must not be copy-assignable");
static_assert(!std::is_move_constructible_v<DebitNoteService>,
              "DebitNoteService must not be move-constructible");
static_assert(!std::is_move_assignable_v<DebitNoteService>,
              "DebitNoteService must not be move-assignable");

int g_failedChecks = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << '\n';
        ++g_failedChecks;
    }
}

class FakeFeeCalculator final : public IFeeCalculator {
public:
    FakeFeeCalculator(FeeType type, Money fixedFee)
        : type_(type), fixedFee_(fixedFee) {}

    FeeType getFeeType() const noexcept override { return type_; }

    Money calculate(const FeeCalculationContext& context) const override {
        lastTariffTime = context.tariffTime;
        if (shouldThrow) {
            throw std::runtime_error("Simulated fee calculation failure");
        }
        return fixedFee_;
    }

    mutable std::optional<DateTime> lastTariffTime;
    bool shouldThrow = false;

private:
    FeeType type_;
    Money fixedFee_;
};

struct DebitNoteSnapshot {
    std::string debitNoteId;
    std::string shipmentId;
    DebitNoteStatus status;
    DateTime createdAt;
    std::optional<DateTime> issuedAt;
    std::optional<std::string> sourceDraftId;
    std::vector<DebitNoteFeeItem> feeItems;
    std::vector<AdjustmentNote> adjustments;

    static DebitNoteSnapshot capture(const DebitNote& dn) {
        return DebitNoteSnapshot{
            dn.debitNoteId(),
            dn.shipmentId(),
            dn.status(),
            dn.createdAt(),
            dn.issuedAt(),
            dn.sourceDraftId(),
            dn.feeItems(),
            dn.adjustments()
        };
    }

    std::unique_ptr<DebitNote> restore() const {
        if (status == DebitNoteStatus::Draft) {
            auto dn = std::make_unique<DebitNote>(debitNoteId, shipmentId, createdAt, feeItems);
            for (const auto& adj : adjustments) {
                dn->addAdjustment(adj);
            }
            return dn;
        }
        DebitNote draft(*sourceDraftId, shipmentId, createdAt, feeItems);
        for (const auto& adj : adjustments) {
            draft.addAdjustment(adj);
        }
        return std::make_unique<DebitNote>(draft.createIssuedSnapshot(debitNoteId, *issuedAt));
    }
};

class InMemoryDebitNoteRepo final : public IDataRepository {
public:
    std::map<std::string, Booking> bookings;
    std::map<std::string, Shipment> shipments;
    std::map<std::string, ShippingRoute> routes;
    std::map<std::string, std::unique_ptr<DebitNote>> debitNotes;
    std::vector<Tariff> tariffs;

    bool failNextCommit = false;
    bool inTransaction = false;
    int rollbackCount = 0;

    void beginTransaction() override {
        if (inTransaction) {
            throw std::logic_error("Nested transaction not supported");
        }
        inTransaction = true;
        backupDebitNotes_.clear();
        for (const auto& kv : debitNotes) {
            backupDebitNotes_.push_back(DebitNoteSnapshot::capture(*kv.second));
        }
    }

    void commit() override {
        if (failNextCommit) {
            failNextCommit = false;
            throw std::runtime_error("Simulated commit failure");
        }
        inTransaction = false;
        backupDebitNotes_.clear();
    }

    void rollback() override {
        if (!inTransaction) {
            return;
        }
        debitNotes.clear();
        for (const auto& snap : backupDebitNotes_) {
            auto restored = snap.restore();
            const std::string id = restored->debitNoteId();
            debitNotes.insert_or_assign(id, std::move(restored));
        }
        backupDebitNotes_.clear();
        inTransaction = false;
        ++rollbackCount;
    }

    bool isInTransaction() const noexcept override { return inTransaction; }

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

    ShippingLine* findShippingLineById(const std::string&) override { return nullptr; }
    const ShippingLine* findShippingLineById(const std::string&) const override { return nullptr; }
    bool existsShippingLine(const std::string&) const override { return false; }
    std::vector<const ShippingLine*> getAllShippingLines() const override { return {}; }
    void saveShippingLine(const ShippingLine&) override {}

    ShippingRoute* findShippingRouteById(const std::string& id) override {
        auto it = routes.find(id);
        return (it == routes.end()) ? nullptr : &it->second;
    }
    const ShippingRoute* findShippingRouteById(const std::string& id) const override {
        auto it = routes.find(id);
        return (it == routes.end()) ? nullptr : &it->second;
    }
    bool existsShippingRoute(const std::string& id) const override { return routes.count(id) > 0; }
    std::vector<const ShippingRoute*> getAllShippingRoutes() const override {
        std::vector<const ShippingRoute*> out;
        for (const auto& kv : routes) out.push_back(&kv.second);
        return out;
    }
    void saveShippingRoute(const ShippingRoute& route) override {
        routes.insert_or_assign(route.getShippingRouteId(), route);
    }

    Tariff* findTariffById(const std::string&) override { return nullptr; }
    const Tariff* findTariffById(const std::string&) const override { return nullptr; }
    bool existsTariff(const std::string&) const override { return false; }
    std::vector<const Tariff*> getAllTariffs() const override {
        std::vector<const Tariff*> out;
        for (const auto& t : tariffs) out.push_back(&t);
        return out;
    }
    void saveTariff(const Tariff& tariff) override { tariffs.push_back(tariff); }

private:
    std::vector<DebitNoteSnapshot> backupDebitNotes_;
};

void seedCompletedShipment(InMemoryDebitNoteRepo& repo, const std::string& id) {
    const DateTime bookingDate(2026, 12, 1, 9, 0, 0);
    const DateTime cutOff(2026, 12, 3, 17, 0, 0);
    const DateTime departedAt(2026, 12, 4, 8, 0, 0);
    const DateTime arrivedAt(2026, 12, 10, 8, 0, 0);
    const DateTime completedAt(2026, 12, 18, 12, 0, 0);

    Booking booking(id, "CUST-01", "LINE-1", "ROUTE-1", bookingDate, cutOff,
                    {CargoItem("Electronics", Money(2000000))});
    Shipment shipment(id, "LINE-1", "ROUTE-1", bookingDate);
    shipment.assignContainer("CONT-01");
    shipment.advanceStatus(ShipmentStatus::InTransit, departedAt);
    shipment.advanceStatus(ShipmentStatus::ArrivedAtPort, arrivedAt);
    shipment.addSurcharge(SurchargeRecord(SurchargeType::THC, Money(150000), arrivedAt));
    shipment.advanceStatus(ShipmentStatus::Completed, completedAt);

    ShippingRoute route("ROUTE-1", "HCM - SGP", 1200, {"LINE-1"});
    Tariff tariff(
        "LINE-1",
        "ROUTE-1",
        DateTime(2026, 1, 1, 0, 0, 0),
        DateTime(2027, 1, 1, 0, 0, 0),
        Money(1000),
        5,
        5,
        {DemDetTier(1, std::nullopt, Money(50000))},
        {DemDetTier(1, std::nullopt, Money(50000))},
        {},
        {});

    repo.saveBooking(booking);
    repo.saveShipment(shipment);
    repo.saveShippingRoute(route);
    repo.saveTariff(tariff);
}

void testCompletedLifecycleAdjustmentUndoAndIssue() {
    InMemoryDebitNoteRepo repo;
    seedCompletedShipment(repo, "SH-001");

    FakeClock clock(DateTime(2026, 12, 19, 9, 0, 0));
    FakeAuditLogger auditLogger;
    AuditLog auditLog(clock, auditLogger);
    UndoService undoService(repo, auditLog);

    FakeFeeCalculator freightCalc(FeeType::Freight, Money(1200000));
    FakeFeeCalculator demCalc(FeeType::DEM, Money(150000));
    FakeFeeCalculator detCalc(FeeType::DET, Money(100000));

    DebitNoteService service(repo, clock, auditLog, undoService, freightCalc, demCalc, detCalc);

    // Sai vai trò (NVDH) bị từ chối và ghi nhận thất bại vào AuditLog.
    const DebitNoteOperationResult denied =
        service.createDraftDebitNote("NVDH", "DN-DRAFT-1", "SH-001", "CORR-1");
    check(!denied.succeeded(), "NVDH cannot create draft DebitNote");
    check(auditLogger.entryCount() == 1, "denied creation recorded in AuditLog");

    // Tạo DebitNote nháp thành công cho Shipment Completed.
    const DebitNoteOperationResult created =
        service.createDraftDebitNote("NVCT", "DN-DRAFT-1", "SH-001", "CORR-2");
    check(created.succeeded(), "NVCT creates draft DebitNote");
    check(created.auditLogged(), "draft creation audited");
    check(undoService.pendingCount(Role::NVCT) == 1, "undo command registered for draft creation");

    check(freightCalc.lastTariffTime.has_value() &&
              *freightCalc.lastTariffTime == DateTime(2026, 12, 1, 9, 0, 0),
          "Freight uses bookingDate as tariffTime");
    check(demCalc.lastTariffTime.has_value() &&
              *demCalc.lastTariffTime == DateTime(2026, 12, 10, 8, 0, 0),
          "DEM uses arrivedAt as tariffTime");
    check(detCalc.lastTariffTime.has_value() &&
              *detCalc.lastTariffTime == DateTime(2026, 12, 10, 8, 0, 0),
          "DET uses arrivedAt as tariffTime");

    const DebitNote* draft = service.findDebitNoteById("DN-DRAFT-1");
    check(draft != nullptr && draft->isDraft(), "draft stored in repository");
    // 2,000,000 (CARGO_VALUE) + 1,200,000 (FREIGHT) + 150,000 (DEM) + 100,000 (DET) + 150,000 (THC) = 3,600,000.
    check(draft != nullptr && draft->calculateInitialTotal() == Money(3600000),
          "draft initial total includes cargo value, freight, DEM, DET and surcharge");

    // Thêm phiếu điều chỉnh và hoàn tác phiếu điều chỉnh qua UndoService.
    clock.advanceHours(1);
    const DebitNoteOperationResult adjRes = service.addAdjustment(
        "NVCT", "DN-DRAFT-1", "ADJ-1", "DEM", -50000, "Discount agreed", "CORR-3");
    check(adjRes.succeeded(), "adjustment added to draft");
    check(draft->calculateAdjustedTotal() == Money(3550000), "adjusted total reflects -50000");
    check(undoService.pendingCount(Role::NVCT) == 2, "undo stack has 2 NVCT commands");

    const UndoResult undoAdj = undoService.undoLast("NVCT", "CORR-4");
    check(undoAdj.succeeded(), "undo last adjustment succeeds");
    check(draft->calculateAdjustedTotal() == Money(3600000), "total restored after undo adjustment");

    // Thêm điều chỉnh mới rồi phát hành chứng từ bất biến.
    const DebitNoteOperationResult adj2Res = service.addAdjustment(
        "NVCT", "DN-DRAFT-1", "ADJ-2", "FREIGHT", 100000, "Fuel update", "CORR-5");
    check(adj2Res.succeeded(), "second adjustment added");

    clock.advanceHours(2);
    const DebitNoteOperationResult issuedRes =
        service.issueDebitNote("NVCT", "DN-DRAFT-1", "DN-ISSUED-1", "CORR-6");
    check(issuedRes.succeeded(), "DebitNote issued successfully");
    check(service.findDebitNoteById("DN-DRAFT-1") == nullptr, "draft replaced upon issue");

    const DebitNote* issued = service.findDebitNoteById("DN-ISSUED-1");
    check(issued != nullptr && issued->isIssued(), "issued DebitNote exists");
    check(issued != nullptr && issued->sourceDraftId() == std::optional<std::string>("DN-DRAFT-1"),
          "issued DebitNote links to sourceDraftId");
    check(issued != nullptr && issued->calculateAdjustedTotal() == Money(3700000),
          "issued DebitNote preserves effective adjustments");

    // C-40: Không thể điều chỉnh hay hoàn tác chứng từ sau khi đã phát hành.
    const DebitNoteOperationResult postIssueAdj = service.addAdjustment(
        "NVCT", "DN-ISSUED-1", "ADJ-3", "DEM", 10000, "Late edit", "CORR-7");
    check(!postIssueAdj.succeeded(), "cannot adjust issued DebitNote");

    const UndoResult undoAfterIssue = undoService.undoLast("NVCT", "CORR-8");
    check(!undoAfterIssue.succeeded(), "undo after issue is rejected safely (C-40)");
}

void testCancelledShipmentAndRollbackSafety() {
    InMemoryDebitNoteRepo repo;
    const DateTime createdAt(2026, 12, 1, 9, 0, 0);
    const DateTime cutOff(2026, 12, 3, 17, 0, 0);
    const DateTime cancelledAt(2026, 12, 2, 10, 0, 0);

    Booking booking("SH-CANCEL", "CUST-02", "LINE-1", "ROUTE-1", createdAt, cutOff,
                    {CargoItem("Tea", Money(500000))});
    Shipment shipment("SH-CANCEL", "LINE-1", "ROUTE-1", createdAt);
    shipment.addSurcharge(SurchargeRecord(SurchargeType::THC, Money(100000), createdAt));
    shipment.cancel(Money(250000), cancelledAt);
    repo.saveBooking(booking);
    repo.saveShipment(shipment);

    FakeClock clock(DateTime(2026, 12, 2, 12, 0, 0));
    FakeAuditLogger auditLogger;
    AuditLog auditLog(clock, auditLogger);
    UndoService undoService(repo, auditLog);
    FakeFeeCalculator freightCalc(FeeType::Freight, Money(1));
    FakeFeeCalculator demCalc(FeeType::DEM, Money(0));
    FakeFeeCalculator detCalc(FeeType::DET, Money(0));

    DebitNoteService service(repo, clock, auditLog, undoService, freightCalc, demCalc, detCalc);

    // Giả lập lỗi commit -> TransactionScope tự rollback và không đăng ký Undo.
    repo.failNextCommit = true;
    const DebitNoteOperationResult failedCommit =
        service.createDraftDebitNote("NVCT", "DN-CANCEL-1", "SH-CANCEL", "CORR-C1");
    check(!failedCommit.succeeded(), "commit failure returns failed result");
    check(repo.rollbackCount == 1, "transaction rolled back on commit failure");
    check(service.findDebitNoteById("DN-CANCEL-1") == nullptr, "no partial DebitNote left");
    check(undoService.pendingCount(Role::NVCT) == 0, "no Undo command pushed on failed commit");

    // Tạo lại bình thường cho lô hàng hủy -> gồm phí hủy + phụ phí phát sinh trước hủy (P1-06).
    const DebitNoteOperationResult created =
        service.createDraftDebitNote("NVCT", "DN-CANCEL-1", "SH-CANCEL", "CORR-C2");
    check(created.succeeded(), "cancelled shipment DebitNote created");
    const DebitNote* dn = service.findDebitNoteById("DN-CANCEL-1");
    check(dn != nullptr && dn->feeItems().size() == 2 &&
              dn->calculateInitialTotal() == Money(350000),
          "cancelled shipment bills cancellation fee plus pre-cancellation surcharges");

    // Giả lập lỗi commit khi addAdjustment -> hoàn tác sạch trong RAM và không đăng ký Undo (P0-04).
    const std::size_t pendingBeforeAdjFail = undoService.pendingCount(Role::NVCT);
    repo.failNextCommit = true;
    const DebitNoteOperationResult failedAdj = service.addAdjustment(
        "NVCT", "DN-CANCEL-1", "ADJ-FAIL-1", "CANCELLATION_FEE", -50000, "Rollback test", "CORR-C2B");
    check(!failedAdj.succeeded(), "addAdjustment commit failure returns failed result");
    const DebitNote* dnAfterAdjFail = service.findDebitNoteById("DN-CANCEL-1");
    check(dnAfterAdjFail != nullptr && dnAfterAdjFail->adjustments().empty(),
          "no partial AdjustmentNote left on DebitNote after commit failure");
    check(undoService.pendingCount(Role::NVCT) == pendingBeforeAdjFail,
          "no Undo command pushed when addAdjustment commit fails");

    // Kiểm tra EC-17 (P1-05): lỗi ghi AuditLog sau khi commit trả succeeded == false, auditLogged == false nhưng dữ liệu đã commit.
    auditLogger.setFailNextAppend(true);
    const DebitNoteOperationResult issuedEc17 =
        service.issueDebitNote("NVCT", "DN-CANCEL-1", "DN-CANCEL-ISSUED", "CORR-C3");
    check(!issuedEc17.succeeded(), "EC-17 reports failure when audit log fails");
    check(!issuedEc17.auditLogged(), "auditLogged flag reports EC-17 failure accurately");
    check(service.findDebitNoteById("DN-CANCEL-ISSUED") != nullptr,
          "issued DebitNote remains committed even when EC-17 audit logging fails");
}

} // namespace

void testZeroDemDetOmittedAndLookupRoleAudit() {
    InMemoryDebitNoteRepo repo;
    seedCompletedShipment(repo, "SH-ZERO");

    FakeClock clock(DateTime(2026, 12, 19, 9, 0, 0));
    FakeAuditLogger auditLogger;
    AuditLog auditLog(clock, auditLogger);
    UndoService undoService(repo, auditLog);

    FakeFeeCalculator freightCalc(FeeType::Freight, Money(1200000));
    FakeFeeCalculator demCalc(FeeType::DEM, Money(0));
    FakeFeeCalculator detCalc(FeeType::DET, Money(0));

    DebitNoteService service(repo, clock, auditLog, undoService, freightCalc, demCalc, detCalc);

    const DebitNoteOperationResult created =
        service.createDraftDebitNote("NVCT", "DN-ZERO-1", "SH-ZERO", "CORR-Z1");
    check(created.succeeded(), "NVCT creates draft DebitNote with zero DEM/DET");

    const DebitNote* draft = service.findDebitNoteById("DN-ZERO-1");
    check(draft != nullptr, "draft DebitNote exists");
    if (draft != nullptr) {
        // Expected items: CARGO_VALUE (2,000,000), FREIGHT (1,200,000), SURCHARGE_THC (150,000) -> 3 items, total 3,350,000.
        check(draft->feeItems().size() == 3, "zero DEM and DET items are omitted from DebitNote");
        check(draft->calculateInitialTotal() == Money(3350000),
              "initial total includes cargo value, freight, and surcharge without zero DEM/DET");
        bool hasCargoValue = false;
        bool hasDemOrDet = false;
        for (const DebitNoteFeeItem& item : draft->feeItems()) {
            if (item.feeItemId() == "CARGO_VALUE") {
                hasCargoValue = true;
            }
            if (item.feeItemId() == "DEM" || item.feeItemId() == "DET") {
                hasDemOrDet = true;
            }
        }
        check(hasCargoValue, "CARGO_VALUE fee item is present for Completed shipment");
        check(!hasDemOrDet, "DEM and DET fee items are not inserted when zero");
    }

    const std::size_t auditBeforeLookup = auditLogger.entryCount();
    std::string errMsg;
    check(service.findDebitNoteById("NVDH", "DN-ZERO-1", "CORR-Z2", &errMsg) == nullptr,
          "NVDH rejected from looking up DebitNote by ID");
    check(!errMsg.empty(), "error message populated on unauthorized lookup by ID");
    check(auditLogger.entryCount() == auditBeforeLookup + 1,
          "unauthorized lookup by ID recorded in AuditLog");

    errMsg.clear();
    check(service.findDebitNotesByShipmentId("", "SH-ZERO", "CORR-Z3", &errMsg).empty(),
          "missing role rejected from looking up DebitNotes by shipment");
    check(!errMsg.empty(), "error message populated on missing role lookup by shipment");
    check(auditLogger.entryCount() == auditBeforeLookup + 2,
          "missing role lookup by shipment recorded in AuditLog");

    errMsg.clear();
    const DebitNote* allowed = service.findDebitNoteById("NVCT", "DN-ZERO-1", "CORR-Z4", &errMsg);
    check(allowed != nullptr && errMsg.empty(), "NVCT authorized to look up DebitNote by ID");
    const std::vector<const DebitNote*> allowedList =
        service.findDebitNotesByShipmentId("NVCT", "SH-ZERO", "CORR-Z5", &errMsg);
    check(allowedList.size() == 1 && errMsg.empty(),
          "NVCT authorized to look up DebitNotes by shipment");
}

int main() {
    testCompletedLifecycleAdjustmentUndoAndIssue();
    testCancelledShipmentAndRollbackSafety();
    testZeroDemDetOmittedAndLookupRoleAudit();

    if (g_failedChecks != 0) {
        std::cerr << "DebitNoteServiceTest failed with " << g_failedChecks << " error(s).\n";
        return EXIT_FAILURE;
    }
    std::cout << "DebitNoteServiceTest passed.\n";
    return EXIT_SUCCESS;
}
