#include "domain/customer/CustomerOperationService.h"

#include "domain/audit/AuditLog.h"
#include "domain/audit/AuditLogEntry.h"
#include "domain/booking/Booking.h"
#include "domain/booking/CargoItem.h"
#include "domain/booking/Shipment.h"
#include "domain/booking/ShipmentStatus.h"
#include "domain/common/DateTime.h"
#include "domain/customer/Customer.h"
#include "domain/customer/CustomerOperation.h"
#include "domain/customer/CustomerOperationStatus.h"
#include "domain/documents/DebitNote.h"
#include "domain/fees/Money.h"
#include "domain/interfaces/IAuditLogger.h"
#include "domain/interfaces/IDataRepository.h"
#include "fakes/FakeAuditLogger.h"
#include "fakes/FakeClock.h"

#include <cstdlib>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {

using logistics::AuditActionKind;
using logistics::AuditLog;
using logistics::AuditLogEntry;
using logistics::Booking;
using logistics::CargoItem;
using logistics::Container;
using logistics::Customer;
using logistics::CustomerOperation;
using logistics::CustomerOperationService;
using logistics::CustomerOperationStatus;
using logistics::CustomerOperationSyncResult;
using logistics::CustomerOperationSyncStatus;
using logistics::DateTime;
using logistics::DebitNote;
using logistics::DebitNoteFeeItem;
using logistics::FakeAuditLogger;
using logistics::FakeClock;
using logistics::IAuditLogger;
using logistics::IDataRepository;
using logistics::Money;
using logistics::Shipment;
using logistics::ShipmentStatus;
using logistics::ShippingLine;
using logistics::ShippingRoute;
using logistics::Tariff;
using logistics::TransactionScope;

static_assert(!std::is_default_constructible_v<CustomerOperationService>,
              "CustomerOperationService must not be default-constructible");
static_assert(!std::is_copy_constructible_v<CustomerOperationService>,
              "CustomerOperationService must not be copy-constructible");
static_assert(!std::is_copy_assignable_v<CustomerOperationService>,
              "CustomerOperationService must not be copy-assignable");
static_assert(!std::is_move_constructible_v<CustomerOperationService>,
              "CustomerOperationService must not be move-constructible");
static_assert(!std::is_move_assignable_v<CustomerOperationService>,
              "CustomerOperationService must not be move-assignable");
static_assert(std::is_constructible_v<CustomerOperationService, IDataRepository&, AuditLog&>,
              "CustomerOperationService must accept IDataRepository& and AuditLog&");

// Stub cục bộ hiện thực IDataRepository (đầy đủ giao dịch cho Customer/Booking/Shipment/Operation/DebitNote),
// cô lập khỏi lỗi biên dịch hiện tại ở src/domain/fees/Tariff.cpp khi link FakeDataRepository.
class LocalOperationRepo final : public IDataRepository {
public:
    void beginTransaction() override {
        if (inTransaction_) {
            throw std::logic_error("Transaction is already active");
        }
        snapshot_ = std::make_unique<Snapshot>();
        snapshot_->customers = cloneMap(customers_);
        snapshot_->bookings = cloneMap(bookings_);
        snapshot_->shipments = cloneMap(shipments_);
        snapshot_->operations = cloneMap(operations_);
        inTransaction_ = true;
    }

    void commit() override {
        if (!inTransaction_) {
            throw std::logic_error("No active transaction");
        }
        snapshot_.reset();
        inTransaction_ = false;
    }

    void rollback() override {
        if (!inTransaction_ || !snapshot_) {
            throw std::logic_error("No active transaction");
        }
        restoreMap(customers_, snapshot_->customers);
        restoreMap(bookings_, snapshot_->bookings);
        restoreMap(shipments_, snapshot_->shipments);
        restoreMap(operations_, snapshot_->operations);
        for (const std::string& id : snapshot_->addedDebitNoteIds) {
            debitNotes_.erase(id);
        }
        for (auto& [id, ptr] : snapshot_->removedDraftDebitNotes) {
            debitNotes_[id] = std::move(ptr);
        }
        snapshot_.reset();
        inTransaction_ = false;
    }

    bool isInTransaction() const noexcept override { return inTransaction_; }

    Customer* findCustomerById(const std::string& id) override { return findPtr(customers_, id); }
    const Customer* findCustomerById(const std::string& id) const override {
        return findConstPtr(customers_, id);
    }
    bool existsCustomer(const std::string& id) const override {
        return customers_.find(id) != customers_.end();
    }
    std::vector<const Customer*> getAllCustomers() const override { return collectAll(customers_); }
    void saveCustomer(const Customer& c) override {
        customers_[c.getCustomerId()] = std::make_unique<Customer>(c);
    }

    Booking* findBookingById(const std::string& id) override { return findPtr(bookings_, id); }
    const Booking* findBookingById(const std::string& id) const override {
        return findConstPtr(bookings_, id);
    }
    bool existsBooking(const std::string& id) const override {
        return bookings_.find(id) != bookings_.end();
    }
    std::vector<const Booking*> getAllBookings() const override { return collectAll(bookings_); }
    void saveBooking(const Booking& b) override {
        bookings_[b.getBookingId()] = std::make_unique<Booking>(b);
    }

    Shipment* findShipmentById(const std::string& id) override { return findPtr(shipments_, id); }
    const Shipment* findShipmentById(const std::string& id) const override {
        return findConstPtr(shipments_, id);
    }
    bool existsShipment(const std::string& id) const override {
        return shipments_.find(id) != shipments_.end();
    }
    std::vector<const Shipment*> getAllShipments() const override { return collectAll(shipments_); }
    void saveShipment(const Shipment& s) override {
        shipments_[s.getShipmentId()] = std::make_unique<Shipment>(s);
    }

    CustomerOperation* findCustomerOperationById(const std::string& id) override {
        return findPtr(operations_, id);
    }
    const CustomerOperation* findCustomerOperationById(const std::string& id) const override {
        return findConstPtr(operations_, id);
    }
    bool existsCustomerOperation(const std::string& id) const override {
        return operations_.find(id) != operations_.end();
    }
    std::vector<const CustomerOperation*> getAllCustomerOperations() const override {
        return collectAll(operations_);
    }
    void saveCustomerOperation(const CustomerOperation& op) override {
        operations_[op.getBookingId()] = std::make_unique<CustomerOperation>(op);
    }

    Container* findContainerById(const std::string&) override { return nullptr; }
    const Container* findContainerById(const std::string&) const override { return nullptr; }
    bool existsContainer(const std::string&) const override { return false; }
    std::vector<const Container*> getAllContainers() const override { return {}; }
    void saveContainer(const Container&) override {}

    DebitNote* findDebitNoteById(const std::string& id) override {
        return findPtr(debitNotes_, id);
    }
    const DebitNote* findDebitNoteById(const std::string& id) const override {
        return findConstPtr(debitNotes_, id);
    }
    bool existsDebitNote(const std::string& id) const override {
        return debitNotes_.find(id) != debitNotes_.end();
    }
    std::vector<const DebitNote*> getAllDebitNotes() const override {
        return collectAll(debitNotes_);
    }
    void addDebitNote(std::unique_ptr<DebitNote> dn) override {
        const std::string id = dn->debitNoteId();
        debitNotes_.emplace(id, std::move(dn));
        if (inTransaction_ && snapshot_) {
            snapshot_->addedDebitNoteIds.insert(id);
        }
    }
    bool removeDraftDebitNote(const std::string& id) override {
        const auto it = debitNotes_.find(id);
        if (it == debitNotes_.end() || !it->second || !it->second->isDraft()) {
            return false;
        }
        if (inTransaction_ && snapshot_) {
            if (snapshot_->addedDebitNoteIds.erase(id) == 0) {
                snapshot_->removedDraftDebitNotes[id] = std::move(it->second);
            }
        }
        debitNotes_.erase(it);
        return true;
    }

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
    template <typename T>
    static std::unordered_map<std::string, T> cloneMap(
        const std::unordered_map<std::string, std::unique_ptr<T>>& src) {
        std::unordered_map<std::string, T> out;
        for (const auto& [id, ptr] : src) {
            if (ptr) {
                out.emplace(id, *ptr);
            }
        }
        return out;
    }

    template <typename T>
    static void restoreMap(std::unordered_map<std::string, std::unique_ptr<T>>& dst,
                           const std::unordered_map<std::string, T>& snap) {
        dst.clear();
        for (const auto& [id, val] : snap) {
            dst.emplace(id, std::make_unique<T>(val));
        }
    }

    template <typename T>
    static T* findPtr(std::unordered_map<std::string, std::unique_ptr<T>>& map,
                      const std::string& id) {
        const auto it = map.find(id);
        return it != map.end() ? it->second.get() : nullptr;
    }

    template <typename T>
    static const T* findConstPtr(const std::unordered_map<std::string, std::unique_ptr<T>>& map,
                                 const std::string& id) {
        const auto it = map.find(id);
        return it != map.end() ? it->second.get() : nullptr;
    }

    template <typename T>
    static std::vector<const T*> collectAll(
        const std::unordered_map<std::string, std::unique_ptr<T>>& map) {
        std::vector<const T*> out;
        out.reserve(map.size());
        for (const auto& [id, ptr] : map) {
            (void)id;
            if (ptr) {
                out.push_back(ptr.get());
            }
        }
        return out;
    }

    struct Snapshot {
        std::unordered_map<std::string, Customer> customers;
        std::unordered_map<std::string, Booking> bookings;
        std::unordered_map<std::string, Shipment> shipments;
        std::unordered_map<std::string, CustomerOperation> operations;
        std::unordered_set<std::string> addedDebitNoteIds;
        std::unordered_map<std::string, std::unique_ptr<DebitNote>> removedDraftDebitNotes;
    };

    bool inTransaction_ = false;
    std::unordered_map<std::string, std::unique_ptr<Customer>> customers_;
    std::unordered_map<std::string, std::unique_ptr<Booking>> bookings_;
    std::unordered_map<std::string, std::unique_ptr<Shipment>> shipments_;
    std::unordered_map<std::string, std::unique_ptr<CustomerOperation>> operations_;
    std::unordered_map<std::string, std::unique_ptr<DebitNote>> debitNotes_;
    std::unique_ptr<Snapshot> snapshot_;
};

int g_failedChecks = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << '\n';
        ++g_failedChecks;
    }
}

Booking makeBooking(const std::string& bookingId,
                    const std::string& customerId,
                    const std::string& lineId = "LINE-01",
                    const std::string& routeId = "ROUTE-01") {
    return Booking(bookingId,
                   customerId,
                   lineId,
                   routeId,
                   DateTime(2026, 12, 10, 8, 0, 0),
                   DateTime(2026, 12, 12, 18, 0, 0),
                   {CargoItem("Coffee Beans", Money(500000))});
}

Shipment makeShipment(const std::string& shipmentId,
                      const std::string& lineId = "LINE-01",
                      const std::string& routeId = "ROUTE-01") {
    return Shipment(shipmentId, lineId, routeId, DateTime(2026, 12, 10, 8, 0, 0));
}

std::unique_ptr<DebitNote> makeDraftDebitNote(const std::string& dnId,
                                              const std::string& shipmentId) {
    return std::make_unique<DebitNote>(
        dnId,
        shipmentId,
        DateTime(2026, 12, 15, 10, 0, 0),
        std::vector<DebitNoteFeeItem>{DebitNoteFeeItem("FREIGHT", "Ocean Freight", Money(1000000))});
}

std::unique_ptr<DebitNote> makeIssuedDebitNote(const std::string& draftId,
                                               const std::string& issuedId,
                                               const std::string& shipmentId) {
    DebitNote draft(
        draftId,
        shipmentId,
        DateTime(2026, 12, 15, 10, 0, 0),
        std::vector<DebitNoteFeeItem>{DebitNoteFeeItem("FREIGHT", "Ocean Freight", Money(1000000))});
    return std::make_unique<DebitNote>(
        draft.createIssuedSnapshot(issuedId, DateTime(2026, 12, 15, 12, 0, 0)));
}

void testCompletedLifecycleInsideOuterTransaction() {
    LocalOperationRepo repo;
    FakeClock clock(DateTime(2026, 12, 20, 10, 0, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    CustomerOperationService service(repo, auditLog);

    repo.saveCustomer(Customer("CUST-001", "Nguyen Van A", "0912345678"));

    // Điểm chạm 1: tạo Booking + Shipment + CustomerOperation trong cùng 1 giao dịch ngoài cùng.
    {
        TransactionScope scope(repo);
        repo.saveBooking(makeBooking("BK-001", "CUST-001"));
        repo.saveShipment(makeShipment("BK-001"));

        CustomerOperationSyncResult res =
            service.recordOnBookingCreated("NVDH", "CUST-001", "BK-001", "CORR-BK-1");
        check(res.succeeded() && res.status() == CustomerOperationSyncStatus::Succeeded,
              "recordOnBookingCreated succeeds inside active transaction");
        check(res.operation().has_value() &&
                  res.operation()->getStatus() == CustomerOperationStatus::InProgress &&
                  !res.operation()->getIssuedDebitNoteId().has_value(),
              "created operation is InProgress without issuedDebitNoteId");
        check(res.auditChange().has_value() &&
                  res.auditChange()->beforeValue().empty() &&
                  !res.auditChange()->afterValue().empty(),
              "recordOnBookingCreated returns Create before/after snapshot");
        scope.commit();
    }
    check(repo.existsCustomerOperation("BK-001"), "CustomerOperation committed");

    // Đưa Shipment qua đủ các bước tới Completed và thu hồi Container.
    Shipment completedShipment = *repo.findShipmentById("BK-001");
    completedShipment.assignContainer("CONT-001");
    completedShipment.advanceStatus(ShipmentStatus::InTransit, DateTime(2026, 12, 11, 9, 0, 0));
    completedShipment.advanceStatus(ShipmentStatus::ArrivedAtPort, DateTime(2026, 12, 13, 9, 0, 0));
    completedShipment.advanceStatus(ShipmentStatus::Completed, DateTime(2026, 12, 14, 9, 0, 0));
    completedShipment.detachContainer();
    repo.saveShipment(completedShipment);

    // Điểm chạm 3 (nhánh Completed): phát hành DebitNote và đồng bộ CustomerOperation -> Completed.
    {
        TransactionScope scope(repo);
        repo.addDebitNote(makeIssuedDebitNote("DN-DRAFT-1", "DN-ISSUED-1", "BK-001"));

        CustomerOperationSyncResult res =
            service.updateOnDebitNoteIssued("NVCT", "BK-001", "DN-ISSUED-1", "CORR-DN-1");
        check(res.succeeded() && res.status() == CustomerOperationSyncStatus::Succeeded,
              "updateOnDebitNoteIssued (Completed) succeeds inside active transaction");
        check(res.operation().has_value() &&
                  res.operation()->getStatus() == CustomerOperationStatus::Completed &&
                  res.operation()->getIssuedDebitNoteId() == std::optional<std::string>("DN-ISSUED-1"),
              "operation transitioned to Completed with DN-ISSUED-1");
        check(res.auditChange().has_value() &&
                  !res.auditChange()->beforeValue().empty() &&
                  res.auditChange()->beforeValue() != res.auditChange()->afterValue(),
              "updateOnDebitNoteIssued returns Update before/after snapshot");
        scope.commit();
    }

    const CustomerOperation* savedOp = repo.findCustomerOperationById("BK-001");
    check(savedOp != nullptr && savedOp->getStatus() == CustomerOperationStatus::Completed &&
              savedOp->getIssuedDebitNoteId() == std::optional<std::string>("DN-ISSUED-1"),
          "Completed CustomerOperation persisted");
}

void testCancelledLifecycleAndOuterRollback() {
    LocalOperationRepo repo;
    FakeClock clock(DateTime(2026, 12, 20, 10, 10, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    CustomerOperationService service(repo, auditLog);

    repo.saveCustomer(Customer("CUST-001", "Nguyen Van A", "0912345678"));
    {
        TransactionScope scope(repo);
        repo.saveBooking(makeBooking("BK-002", "CUST-001"));
        repo.saveShipment(makeShipment("BK-002"));
        check(service.recordOnBookingCreated("NVDH", "CUST-001", "BK-002").succeeded(),
              "initial BK-002 operation created");
        scope.commit();
    }

    // Điểm chạm 2: hủy Booking + Shipment -> CancelledPendingDebitNote.
    {
        TransactionScope scope(repo);
        Booking cancelledBooking = *repo.findBookingById("BK-002");
        cancelledBooking.cancel();
        repo.saveBooking(cancelledBooking);

        Shipment cancelledShipment = *repo.findShipmentById("BK-002");
        cancelledShipment.cancel(Money(200000), DateTime(2026, 12, 11, 8, 0, 0));
        repo.saveShipment(cancelledShipment);

        CustomerOperationSyncResult res =
            service.updateOnBookingCancelled("NVDH", "BK-002", "CORR-CANCEL-1");
        check(res.succeeded() &&
                  res.operation()->getStatus() == CustomerOperationStatus::CancelledPendingDebitNote &&
                  !res.operation()->getIssuedDebitNoteId().has_value(),
              "updateOnBookingCancelled transitions to CancelledPendingDebitNote");
        scope.commit();
    }

    // Điểm chạm 3 (nhánh Cancelled): phát hành DebitNote hủy -> Cancelled.
    {
        TransactionScope scope(repo);
        repo.addDebitNote(makeIssuedDebitNote("DN-DRAFT-2", "DN-ISSUED-2", "BK-002"));
        CustomerOperationSyncResult res =
            service.updateOnDebitNoteIssued("NVCT", "BK-002", "DN-ISSUED-2", "CORR-CANCEL-DN");
        check(res.succeeded() &&
                  res.operation()->getStatus() == CustomerOperationStatus::Cancelled &&
                  res.operation()->getIssuedDebitNoteId() == std::optional<std::string>("DN-ISSUED-2"),
              "updateOnDebitNoteIssued transitions CancelledPendingDebitNote -> Cancelled");
        scope.commit();
    }

    // Thử rollback khi Service ngoài cùng không commit sau một lỗi đồng bộ (EC1-18).
    {
        TransactionScope scope(repo);
        repo.saveBooking(makeBooking("BK-ROLLBACK", "CUST-001"));
        CustomerOperationSyncResult failRes =
            service.recordOnBookingCreated("NVDH", "CUST-001", "BK-ROLLBACK");
        check(!failRes.succeeded() &&
                  failRes.status() == CustomerOperationSyncStatus::DataInconsistency,
              "missing Shipment rejected with DataInconsistency");
    }
    check(!repo.existsBooking("BK-ROLLBACK") && !repo.existsCustomerOperation("BK-ROLLBACK"),
          "outer TransactionScope rollback restores repo cleanly");
}

void testPreconditionRejectionsRoleAndNoTransaction() {
    LocalOperationRepo repo;
    FakeClock clock(DateTime(2026, 12, 20, 10, 20, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    CustomerOperationService service(repo, auditLog);

    repo.saveCustomer(Customer("CUST-001", "Nguyen Van A", "0912345678"));
    repo.saveBooking(makeBooking("BK-003", "CUST-001"));
    repo.saveShipment(makeShipment("BK-003"));

    // Gọi ngoài giao dịch bị từ chối với NoActiveTransaction + ghi AuditLog (C1-18..C1-21).
    CustomerOperationSyncResult noTx1 =
        service.recordOnBookingCreated("NVDH", "CUST-001", "BK-003", "CORR-NOTX-1");
    check(noTx1.status() == CustomerOperationSyncStatus::NoActiveTransaction,
          "recordOnBookingCreated outside transaction returns NoActiveTransaction");
    check(!repo.existsCustomerOperation("BK-003"), "no write outside transaction");
    check(logger.entryCount() == 1 && !logger.readAll().back().succeeded(),
          "NoActiveTransaction logged to AuditLog");

    CustomerOperationSyncResult noTx2 =
        service.updateOnBookingCancelled("NVDH", "BK-003", "CORR-NOTX-2");
    check(noTx2.status() == CustomerOperationSyncStatus::NoActiveTransaction,
          "updateOnBookingCancelled outside transaction returns NoActiveTransaction");

    CustomerOperationSyncResult noTx3 =
        service.updateOnDebitNoteIssued("NVCT", "BK-003", "DN-1", "CORR-NOTX-3");
    check(noTx3.status() == CustomerOperationSyncStatus::NoActiveTransaction,
          "updateOnDebitNoteIssued outside transaction returns NoActiveTransaction");

    // Kiểm tra phân quyền chặt theo từng điểm chạm (bảo toàn rawRoleCode trong AuditLog).
    {
        TransactionScope scope(repo);
        CustomerOperationSyncResult badRole1 =
            service.recordOnBookingCreated("NVCT", "CUST-001", "BK-003", "CORR-ROLE-1");
        check(badRole1.status() == CustomerOperationSyncStatus::Unauthorized,
              "NVCT rejected from recordOnBookingCreated");

        CustomerOperationSyncResult badRole2 =
            service.updateOnBookingCancelled("GUEST", "BK-003", "CORR-ROLE-2");
        check(badRole2.status() == CustomerOperationSyncStatus::Unauthorized,
              "invalid role rejected from updateOnBookingCancelled");
        check(logger.readAll().back().roleCode() == "GUEST" &&
                  logger.readAll().back().actionKind() == AuditActionKind::Reject,
              "rawRoleCode preserved in AuditLog");

        CustomerOperationSyncResult badRole3 =
            service.updateOnDebitNoteIssued("NVDH", "BK-003", "DN-1", "CORR-ROLE-3");
        check(badRole3.status() == CustomerOperationSyncStatus::Unauthorized,
              "NVDH rejected from updateOnDebitNoteIssued");
    }
}

void testInconsistencyDraftDebitNoteAndTerminalImmutability() {
    LocalOperationRepo repo;
    FakeClock clock(DateTime(2026, 12, 20, 10, 30, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    CustomerOperationService service(repo, auditLog);

    repo.saveCustomer(Customer("CUST-001", "Nguyen Van A", "0912345678"));
    repo.saveCustomer(Customer("CUST-002", "Tran Thi B", "0987654321"));

    {
        TransactionScope scope(repo);
        repo.saveBooking(makeBooking("BK-010", "CUST-001"));
        repo.saveShipment(makeShipment("BK-010"));

        check(service.recordOnBookingCreated("NVDH", "CUST-002", "BK-010").status() ==
                  CustomerOperationSyncStatus::DataInconsistency,
              "mismatched customerId rejected");

        check(service.recordOnBookingCreated("NVDH", " ", "BK-010").status() ==
                  CustomerOperationSyncStatus::InvalidInput,
              "blank customerId returns InvalidInput");

        check(service.recordOnBookingCreated("NVDH", "CUST-001", "BK-010").succeeded(),
              "first recordOnBookingCreated succeeds");
        check(service.recordOnBookingCreated("NVDH", "CUST-001", "BK-010").status() ==
                  CustomerOperationSyncStatus::DataInconsistency,
              "duplicate recordOnBookingCreated rejected");

        check(service.updateOnBookingCancelled("NVDH", "BK-010").status() ==
                  CustomerOperationSyncStatus::DataInconsistency,
              "updateOnBookingCancelled rejected when Booking/Shipment not Cancelled");
        scope.commit();
    }

    Shipment s = *repo.findShipmentById("BK-010");
    s.assignContainer("CONT-010");
    s.advanceStatus(ShipmentStatus::InTransit, DateTime(2026, 12, 11, 9, 0, 0));
    s.advanceStatus(ShipmentStatus::ArrivedAtPort, DateTime(2026, 12, 13, 9, 0, 0));
    s.advanceStatus(ShipmentStatus::Completed, DateTime(2026, 12, 14, 9, 0, 0));
    s.detachContainer();
    repo.saveShipment(s);

    {
        TransactionScope scope(repo);
        // EC1-10 & C1-16: từ chối DebitNote đang ở trạng thái Draft!
        repo.addDebitNote(makeDraftDebitNote("DN-DRAFT-10", "BK-010"));
        check(service.updateOnDebitNoteIssued("NVCT", "BK-010", "DN-DRAFT-10").status() ==
                  CustomerOperationSyncStatus::DataInconsistency,
              "Draft DebitNote rejected (C1-16, EC1-10)");
        check(repo.findCustomerOperationById("BK-010")->getStatus() ==
                  CustomerOperationStatus::InProgress,
              "operation stays InProgress after Draft DebitNote rejection");

        // EC1-15: từ chối Issued DebitNote thuộc shipmentId khác!
        repo.addDebitNote(makeIssuedDebitNote("DN-DRAFT-OTHER", "DN-ISSUED-OTHER", "BK-OTHER"));
        check(service.updateOnDebitNoteIssued("NVCT", "BK-010", "DN-ISSUED-OTHER").status() ==
                  CustomerOperationSyncStatus::DataInconsistency,
              "Issued DebitNote for different shipmentId rejected (EC1-15)");

        // Thiếu DebitNote -> DataInconsistency.
        check(service.updateOnDebitNoteIssued("NVCT", "BK-010", "DN-MISSING").status() ==
                  CustomerOperationSyncStatus::DataInconsistency,
              "missing DebitNote rejected");

        // Gỡ Draft và thêm Issued hợp lệ -> chuyển sang Completed.
        repo.removeDraftDebitNote("DN-DRAFT-10");
        repo.addDebitNote(makeIssuedDebitNote("DN-DRAFT-10", "DN-ISSUED-10", "BK-010"));
        check(service.updateOnDebitNoteIssued("NVCT", "BK-010", "DN-ISSUED-10").succeeded(),
              "valid Issued DebitNote transitions to Completed");

        // C1-17: bất biến sau khi đạt trạng thái kết thúc Completed -> InvalidStateTransition.
        check(service.updateOnDebitNoteIssued("NVCT", "BK-010", "DN-ISSUED-10").status() ==
                  CustomerOperationSyncStatus::InvalidStateTransition,
              "re-updating terminal Completed operation returns InvalidStateTransition (C1-17)");
        scope.commit();
    }
}

class ThrowingOpAuditLogger final : public IAuditLogger {
public:
    bool append(const AuditLogEntry&) override {
        throw std::runtime_error("Simulated operation audit logger failure");
    }
    std::vector<AuditLogEntry> readAll() const override { return {}; }
    std::vector<AuditLogEntry> findByCorrelationId(const std::string&) const override { return {}; }
    std::vector<AuditLogEntry> findByObjectId(const std::string&) const override { return {}; }
};

void testThrowingAuditLoggerOnPreconditionRejections() {
    LocalOperationRepo repo;
    FakeClock clock(DateTime(2026, 12, 20, 10, 45, 0));
    ThrowingOpAuditLogger logger;
    AuditLog auditLog(clock, logger);
    CustomerOperationService service(repo, auditLog);

    // DRY-03/P2-NEW-03: recordFailure() ném ngoại lệ không được văng ra khỏi Service.
    const CustomerOperationSyncResult unauth =
        service.recordOnBookingCreated("NVCT", "CUST-001", "BK-001", "CORR-THROW-1");
    check(!unauth.succeeded() &&
              unauth.status() == CustomerOperationSyncStatus::Unauthorized &&
              unauth.message().find("audit logging failed - EC-17") != std::string::npos,
          "DRY-03/P2-NEW-03: recordOnBookingCreated catches throwing AuditLogger on Unauthorized");

    const CustomerOperationSyncResult noTxCancel =
        service.updateOnBookingCancelled("NVDH", "BK-001", "CORR-THROW-2");
    check(!noTxCancel.succeeded() &&
              noTxCancel.status() == CustomerOperationSyncStatus::NoActiveTransaction &&
              noTxCancel.message().find("audit logging failed - EC-17") != std::string::npos,
          "DRY-03/P2-NEW-03: updateOnBookingCancelled catches throwing AuditLogger on NoActiveTransaction");

    const CustomerOperationSyncResult noTxIssue =
        service.updateOnDebitNoteIssued("NVCT", "BK-001", "DN-001", "CORR-THROW-3");
    check(!noTxIssue.succeeded() &&
              noTxIssue.status() == CustomerOperationSyncStatus::NoActiveTransaction &&
              noTxIssue.message().find("audit logging failed - EC-17") != std::string::npos,
          "DRY-03/P2-NEW-03: updateOnDebitNoteIssued catches throwing AuditLogger on NoActiveTransaction");
}

} // namespace

int main() {
    testCompletedLifecycleInsideOuterTransaction();
    testCancelledLifecycleAndOuterRollback();
    testPreconditionRejectionsRoleAndNoTransaction();
    testInconsistencyDraftDebitNoteAndTerminalImmutability();
    testThrowingAuditLoggerOnPreconditionRejections();

    if (g_failedChecks != 0) {
        std::cerr << "CustomerOperationServiceTest failed with " << g_failedChecks
                  << " error(s).\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
