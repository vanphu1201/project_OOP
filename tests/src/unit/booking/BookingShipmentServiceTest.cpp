#include "domain/booking/BookingShipmentService.h"

#include "domain/audit/AuditLog.h"
#include "domain/audit/AuditLogEntry.h"
#include "domain/booking/Booking.h"
#include "domain/booking/BookingStatus.h"
#include "domain/booking/CargoItem.h"
#include "domain/booking/Shipment.h"
#include "domain/booking/ShipmentStatus.h"
#include "domain/booking/SurchargeRecord.h"
#include "domain/booking/SurchargeType.h"
#include "domain/common/DateTime.h"
#include "domain/customer/Customer.h"
#include "domain/customer/CustomerOperation.h"
#include "domain/customer/CustomerOperationService.h"
#include "domain/customer/CustomerOperationStatus.h"
#include "domain/documents/DebitNote.h"
#include "domain/fees/Money.h"
#include "domain/interfaces/IAuditLogger.h"
#include "domain/interfaces/IDataRepository.h"
#include "domain/transport/Container.h"
#include "domain/transport/ShippingLine.h"
#include "domain/transport/ShippingRoute.h"
#include "domain/undo/UndoService.h"
#include "fakes/FakeAuditLogger.h"
#include "fakes/FakeClock.h"

#include <cstdlib>
#include <iostream>
#include <limits>
#include <locale>
#include <memory>
#include <optional>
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
using logistics::BookingListResult;
using logistics::BookingShipmentResult;
using logistics::BookingShipmentService;
using logistics::BookingShipmentStatus;
using logistics::BookingStatus;
using logistics::CargoItem;
using logistics::Container;
using logistics::ContainerStatus;
using logistics::Customer;
using logistics::CustomerOperation;
using logistics::CustomerOperationService;
using logistics::CustomerOperationStatus;
using logistics::DateTime;
using logistics::DebitNote;
using logistics::DebitNoteFeeItem;
using logistics::FakeAuditLogger;
using logistics::FakeClock;
using logistics::IAuditLogger;
using logistics::IClock;
using logistics::IDataRepository;
using logistics::Money;
using logistics::Role;
using logistics::Shipment;
using logistics::ShipmentListResult;
using logistics::ShipmentStatus;
using logistics::ShippingLine;
using logistics::ShippingRoute;
using logistics::SurchargeType;
using logistics::Tariff;
using logistics::UndoService;

static_assert(!std::is_default_constructible_v<BookingShipmentService>,
              "BookingShipmentService must not be default-constructible");
static_assert(!std::is_copy_constructible_v<BookingShipmentService>,
              "BookingShipmentService must not be copy-constructible");
static_assert(!std::is_copy_assignable_v<BookingShipmentService>,
              "BookingShipmentService must not be copy-assignable");
static_assert(!std::is_move_constructible_v<BookingShipmentService>,
              "BookingShipmentService must not be move-constructible");
static_assert(!std::is_move_assignable_v<BookingShipmentService>,
              "BookingShipmentService must not be move-assignable");
static_assert(std::is_constructible_v<BookingShipmentService,
                                      IDataRepository&,
                                      const IClock&,
                                      AuditLog&>,
              "BookingShipmentService must accept IDataRepository&, const IClock&, AuditLog&");
static_assert(std::is_constructible_v<BookingShipmentService,
                                      IDataRepository&,
                                      const IClock&,
                                      AuditLog&,
                                      CustomerOperationService*,
                                      UndoService*>,
              "BookingShipmentService must accept optional CustomerOperationService* and UndoService*");

// Stub cục bộ hiện thực IDataRepository (đầy đủ giao dịch cho Customer/Booking/Shipment/
// CustomerOperation/Container/ShippingLine/ShippingRoute/DebitNote + ép lỗi commit/save),
// giúp cô lập khỏi lỗi biên dịch hiện tại của src/domain/fees/Tariff.cpp khi link FakeDataRepository.
class LocalBookingRepo final : public IDataRepository {
public:
    void setFailOnCommit(bool shouldFail) noexcept { failOnCommit_ = shouldFail; }
    void setFailOnSaveShipment(bool shouldFail) noexcept { failOnSaveShipment_ = shouldFail; }
    void setSimulateExistingOperationInTx(bool shouldSimulate) noexcept {
        simulateExistingOperationInTx_ = shouldSimulate;
    }
    void resetDebitNoteScanCount() noexcept { debitNoteScanCount_ = 0; }
    std::size_t debitNoteScanCount() const noexcept { return debitNoteScanCount_; }

    void beginTransaction() override {
        if (inTransaction_) {
            throw std::logic_error("Transaction is already active");
        }
        snapshot_ = std::make_unique<Snapshot>();
        snapshot_->customers = cloneMap(customers_);
        snapshot_->bookings = cloneMap(bookings_);
        snapshot_->shipments = cloneMap(shipments_);
        snapshot_->operations = cloneMap(operations_);
        snapshot_->containers = cloneMap(containers_);
        snapshot_->shippingLines = cloneMap(shippingLines_);
        snapshot_->shippingRoutes = cloneMap(shippingRoutes_);
        inTransaction_ = true;
    }

    void commit() override {
        if (!inTransaction_) {
            throw std::logic_error("No active transaction to commit");
        }
        if (failOnCommit_) {
            throw std::runtime_error("Simulated commit failure");
        }
        snapshot_.reset();
        inTransaction_ = false;
    }

    void rollback() override {
        if (!inTransaction_ || !snapshot_) {
            throw std::logic_error("No active transaction to rollback");
        }
        restoreMap(customers_, snapshot_->customers);
        restoreMap(bookings_, snapshot_->bookings);
        restoreMap(shipments_, snapshot_->shipments);
        restoreMap(operations_, snapshot_->operations);
        restoreMap(containers_, snapshot_->containers);
        restoreMap(shippingLines_, snapshot_->shippingLines);
        restoreMap(shippingRoutes_, snapshot_->shippingRoutes);
        for (const auto& id : snapshot_->addedDebitNoteIds) {
            debitNotes_.erase(id);
        }
        for (auto& [id, ptr] : snapshot_->removedDraftDebitNotes) {
            debitNotes_[id] = std::move(ptr);
        }
        snapshot_.reset();
        inTransaction_ = false;
    }

    bool isInTransaction() const noexcept override { return inTransaction_; }

    // Customer
    Customer* findCustomerById(const std::string& id) override { return findPtr(customers_, id); }
    const Customer* findCustomerById(const std::string& id) const override {
        return findConstPtr(customers_, id);
    }
    bool existsCustomer(const std::string& id) const override {
        return customers_.find(id) != customers_.end();
    }
    std::vector<const Customer*> getAllCustomers() const override { return collectAll(customers_); }
    void saveCustomer(const Customer& customer) override {
        customers_[customer.getCustomerId()] = std::make_unique<Customer>(customer);
    }

    // Booking
    Booking* findBookingById(const std::string& id) override { return findPtr(bookings_, id); }
    const Booking* findBookingById(const std::string& id) const override {
        return findConstPtr(bookings_, id);
    }
    bool existsBooking(const std::string& id) const override {
        return bookings_.find(id) != bookings_.end();
    }
    std::vector<const Booking*> getAllBookings() const override { return collectAll(bookings_); }
    void saveBooking(const Booking& booking) override {
        bookings_[booking.getBookingId()] = std::make_unique<Booking>(booking);
    }

    // Shipment
    Shipment* findShipmentById(const std::string& id) override { return findPtr(shipments_, id); }
    const Shipment* findShipmentById(const std::string& id) const override {
        return findConstPtr(shipments_, id);
    }
    bool existsShipment(const std::string& id) const override {
        return shipments_.find(id) != shipments_.end();
    }
    std::vector<const Shipment*> getAllShipments() const override { return collectAll(shipments_); }
    void saveShipment(const Shipment& shipment) override {
        if (failOnSaveShipment_) {
            throw std::runtime_error("Simulated saveShipment failure");
        }
        shipments_[shipment.getShipmentId()] = std::make_unique<Shipment>(shipment);
    }

    // CustomerOperation
    CustomerOperation* findCustomerOperationById(const std::string& id) override {
        return findPtr(operations_, id);
    }
    const CustomerOperation* findCustomerOperationById(const std::string& id) const override {
        return findConstPtr(operations_, id);
    }
    bool existsCustomerOperation(const std::string& id) const override {
        if (simulateExistingOperationInTx_ && inTransaction_) {
            return true;
        }
        return operations_.find(id) != operations_.end();
    }
    std::vector<const CustomerOperation*> getAllCustomerOperations() const override {
        return collectAll(operations_);
    }
    void saveCustomerOperation(const CustomerOperation& operation) override {
        operations_[operation.getBookingId()] = std::make_unique<CustomerOperation>(operation);
    }

    // Container
    Container* findContainerById(const std::string& id) override {
        return findPtr(containers_, id);
    }
    const Container* findContainerById(const std::string& id) const override {
        return findConstPtr(containers_, id);
    }
    bool existsContainer(const std::string& id) const override {
        return containers_.find(id) != containers_.end();
    }
    std::vector<const Container*> getAllContainers() const override {
        return collectAll(containers_);
    }
    void saveContainer(const Container& container) override {
        containers_[container.getContainerId()] = std::make_unique<Container>(container);
    }

    // DebitNote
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
        ++debitNoteScanCount_;
        return collectAll(debitNotes_);
    }
    void addDebitNote(std::unique_ptr<DebitNote> debitNote) override {
        if (!debitNote) {
            throw std::invalid_argument("DebitNote must not be null");
        }
        const std::string id = debitNote->debitNoteId();
        debitNotes_[id] = std::move(debitNote);
        if (inTransaction_ && snapshot_) {
            snapshot_->addedDebitNoteIds.insert(id);
        }
    }
    bool removeDraftDebitNote(const std::string& debitNoteId) override {
        auto it = debitNotes_.find(debitNoteId);
        if (it == debitNotes_.end() || !it->second) {
            return false;
        }
        if (!it->second->isDraft()) {
            throw std::logic_error("Only draft DebitNote can be removed");
        }
        if (inTransaction_ && snapshot_) {
            if (snapshot_->addedDebitNoteIds.erase(debitNoteId) == 0) {
                snapshot_->removedDraftDebitNotes[debitNoteId] = std::move(it->second);
            }
        }
        debitNotes_.erase(it);
        return true;
    }

    // ShippingLine
    ShippingLine* findShippingLineById(const std::string& id) override {
        return findPtr(shippingLines_, id);
    }
    const ShippingLine* findShippingLineById(const std::string& id) const override {
        return findConstPtr(shippingLines_, id);
    }
    bool existsShippingLine(const std::string& id) const override {
        return shippingLines_.find(id) != shippingLines_.end();
    }
    std::vector<const ShippingLine*> getAllShippingLines() const override {
        return collectAll(shippingLines_);
    }
    void saveShippingLine(const ShippingLine& line) override {
        shippingLines_[line.getShippingLineId()] = std::make_unique<ShippingLine>(line);
    }

    // ShippingRoute
    ShippingRoute* findShippingRouteById(const std::string& id) override {
        return findPtr(shippingRoutes_, id);
    }
    const ShippingRoute* findShippingRouteById(const std::string& id) const override {
        return findConstPtr(shippingRoutes_, id);
    }
    bool existsShippingRoute(const std::string& id) const override {
        return shippingRoutes_.find(id) != shippingRoutes_.end();
    }
    std::vector<const ShippingRoute*> getAllShippingRoutes() const override {
        return collectAll(shippingRoutes_);
    }
    void saveShippingRoute(const ShippingRoute& route) override {
        shippingRoutes_[route.getShippingRouteId()] = std::make_unique<ShippingRoute>(route);
    }

    // Tariff (không dùng trực tiếp trong BookingShipmentService)
    Tariff* findTariffById(const std::string&) override { return nullptr; }
    const Tariff* findTariffById(const std::string&) const override { return nullptr; }
    bool existsTariff(const std::string&) const override { return false; }
    std::vector<const Tariff*> getAllTariffs() const override { return {}; }
    void saveTariff(const Tariff&) override {}

private:
    template <typename T>
    static std::unordered_map<std::string, T> cloneMap(
        const std::unordered_map<std::string, std::unique_ptr<T>>& source) {
        std::unordered_map<std::string, T> out;
        out.reserve(source.size());
        for (const auto& [id, ptr] : source) {
            if (ptr) {
                out.emplace(id, *ptr);
            }
        }
        return out;
    }

    template <typename T>
    static void restoreMap(std::unordered_map<std::string, std::unique_ptr<T>>& target,
                           const std::unordered_map<std::string, T>& snapshot) {
        target.clear();
        target.reserve(snapshot.size());
        for (const auto& [id, val] : snapshot) {
            target.emplace(id, std::make_unique<T>(val));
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
        std::unordered_map<std::string, Container> containers;
        std::unordered_map<std::string, ShippingLine> shippingLines;
        std::unordered_map<std::string, ShippingRoute> shippingRoutes;
        std::unordered_set<std::string> addedDebitNoteIds;
        std::unordered_map<std::string, std::unique_ptr<DebitNote>> removedDraftDebitNotes;
    };

    bool inTransaction_ = false;
    bool failOnCommit_ = false;
    bool failOnSaveShipment_ = false;
    bool simulateExistingOperationInTx_ = false;
    mutable std::size_t debitNoteScanCount_ = 0;

    std::unordered_map<std::string, std::unique_ptr<Customer>> customers_;
    std::unordered_map<std::string, std::unique_ptr<Booking>> bookings_;
    std::unordered_map<std::string, std::unique_ptr<Shipment>> shipments_;
    std::unordered_map<std::string, std::unique_ptr<CustomerOperation>> operations_;
    std::unordered_map<std::string, std::unique_ptr<Container>> containers_;
    std::unordered_map<std::string, std::unique_ptr<DebitNote>> debitNotes_;
    std::unordered_map<std::string, std::unique_ptr<ShippingLine>> shippingLines_;
    std::unordered_map<std::string, std::unique_ptr<ShippingRoute>> shippingRoutes_;
    std::unique_ptr<Snapshot> snapshot_;
};

int gFailures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        ++gFailures;
        std::cerr << "[FAIL] " << message << '\n';
    }
}

void seedBaseMasterData(LocalBookingRepo& repo) {
    repo.saveCustomer(Customer("CUST-01", "Cong ty XNK Saigon", "0901234567"));
    repo.saveShippingLine(ShippingLine("LINE-01", "Maersk", {"ROUTE-01"}));
    repo.saveShippingLine(ShippingLine("LINE-02", "MSC", {"ROUTE-02"}));
    repo.saveShippingRoute(ShippingRoute("ROUTE-01", "Cat Lai - Singapore", 1200, {"LINE-01"}));
    repo.saveShippingRoute(ShippingRoute("ROUTE-02", "Hai Phong - Busan", 2800, {"LINE-02"}));
    repo.saveContainer(Container("CONT-01", ContainerStatus::Available));
    repo.saveContainer(Container("CONT-02", ContainerStatus::Available));
    repo.saveContainer(Container("CONT-OOS", ContainerStatus::OutOfService));
}

std::vector<CargoItem> sampleCargoItems() {
    return {
        CargoItem("Ca phe rang xay", Money(5000000)),
        CargoItem("Ca phe rang xay", Money(5000000)),
        CargoItem("Hat dieu xuat khau", Money(7500000))
    };
}

// 1. Tạo Booking + Shipment đồng bộ ID, CargoItem, tránh trùng ID sẵn có, đồng bộ CustomerOperation & tra cứu.
void testCreateBookingAndShipmentSyncIdAndQueries() {
    LocalBookingRepo repo;
    seedBaseMasterData(repo);

    FakeClock clock(DateTime(2026, 12, 20, 8, 0, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    CustomerOperationService opService(repo, auditLog);
    BookingShipmentService service(repo, clock, auditLog, &opService);

    const DateTime cutOff(2026, 12, 25, 17, 0, 0);
    const BookingShipmentResult created1 = service.createBookingAndShipment(
        "NVDH", " CUST-01 ", " LINE-01 ", " ROUTE-01 ", cutOff, sampleCargoItems(), "CORR-CREATE-1");

    check(created1.succeeded(), "Create booking + shipment should succeed");
    check(created1.status() == BookingShipmentStatus::Succeeded, "Status should be Succeeded");
    check(created1.auditLogged(), "Audit should be logged");
    check(created1.bookingId().has_value() && *created1.bookingId() == "BKG-0001",
          "First auto-generated id should be BKG-0001");
    check(created1.booking().has_value() && created1.shipment().has_value(),
          "Result must carry Booking and Shipment copies");
    check(created1.booking()->getBookingId() == created1.shipment()->getShipmentId(),
          "bookingId must equal shipmentId");
    check(created1.booking()->getBookingDate() == clock.now(),
          "bookingDate must come from IClock");
    check(created1.shipment()->getCreatedAt() == clock.now(),
          "Shipment createdAt must match bookingDate from IClock");
    check(created1.booking()->getCargoItems().size() == 3,
          "All 3 CargoItems (including duplicate names/amounts) must be preserved");
    check(created1.booking()->calculateTotalCargoValue() == Money(17500000),
          "Total cargo value must sum independently");
    check(repo.existsBooking("BKG-0001") && repo.existsShipment("BKG-0001"),
          "Both Booking and Shipment must be saved in repository");
    check(repo.existsCustomerOperation("BKG-0001"),
          "CustomerOperation must be synchronized automatically inside transaction");
    check(repo.findCustomerOperationById("BKG-0001")->getStatus() ==
              CustomerOperationStatus::InProgress,
          "Synchronized CustomerOperation must start in InProgress");

    const auto entries = logger.findByCorrelationId("CORR-CREATE-1");
    check(entries.size() == 1 && entries[0].succeeded() &&
              entries[0].actionKind() == AuditActionKind::Create &&
              entries[0].affectedObjects().size() == 3,
          "Create should record one unified AuditLogEntry with Booking, Shipment, CustomerOperation");

    // Chèn sẵn BKG-0005 vào kho để kiểm tra tự sinh ID tránh trùng (nhảy lên BKG-0006).
    repo.saveBooking(Booking("BKG-0005", "CUST-01", "LINE-01", "ROUTE-01",
                             clock.now(), cutOff, {CargoItem("Tra xanh", Money(1000000))}));
    repo.saveShipment(Shipment("BKG-0005", "LINE-01", "ROUTE-01", clock.now()));

    const BookingShipmentResult created2 = service.createBookingAndShipment(
        "NVDH", "CUST-01", "LINE-01", "ROUTE-01", cutOff,
        {CargoItem("Tieu den", Money(2000000))}, "CORR-CREATE-2");
    check(created2.succeeded() && created2.bookingId().has_value() &&
              *created2.bookingId() == "BKG-0006",
          "Auto-generated ID must skip existing repository IDs and produce BKG-0006");
    check(created2.booking()->getBookingId() == created2.shipment()->getShipmentId(),
          "Second pair must also keep bookingId == shipmentId");

    // Kiểm tra tra cứu chỉ đọc cho cả NVDH và NVCT.
    const BookingShipmentResult foundNvct = service.findBookingAndShipment("NVCT", "BKG-0001");
    check(foundNvct.succeeded() && foundNvct.bookingId() == std::optional<std::string>("BKG-0001"),
          "NVCT must be allowed to find Booking and Shipment");

    const BookingListResult bookings = service.listBookings("NVCT");
    check(bookings.succeeded() && bookings.bookings().size() == 3 &&
              bookings.bookings()[0].getBookingId() == "BKG-0001" &&
              bookings.bookings()[1].getBookingId() == "BKG-0005" &&
              bookings.bookings()[2].getBookingId() == "BKG-0006",
          "listBookings must return all bookings sorted by bookingId");

    const ShipmentListResult shipments = service.listShipments("NVDH");
    check(shipments.succeeded() && shipments.shipments().size() == 3 &&
              shipments.shipments()[0].getShipmentId() == "BKG-0001" &&
              shipments.shipments()[2].getShipmentId() == "BKG-0006",
          "listShipments must return all shipments sorted by shipmentId");

    const BookingShipmentResult notFound = service.findBookingAndShipment("NVDH", "BKG-9999");
    check(!notFound.succeeded() &&
              notFound.status() == BookingShipmentStatus::BookingOrShipmentNotFound,
          "Missing bookingId should return BookingOrShipmentNotFound");
}

// 2. Thiếu Customer, thiếu tuyến/hãng, hãng không khai thác tuyến và lỗi dữ liệu đầu vào.
void testValidationMissingCustomerAndInvalidInput() {
    LocalBookingRepo repo;
    seedBaseMasterData(repo);

    FakeClock clock(DateTime(2026, 12, 20, 8, 0, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    BookingShipmentService service(repo, clock, auditLog);

    const DateTime cutOff(2026, 12, 25, 17, 0, 0);

    const BookingShipmentResult missingCustomer = service.createBookingAndShipment(
        "NVDH", "CUST-404", "LINE-01", "ROUTE-01", cutOff, sampleCargoItems(), "CORR-NO-CUST");
    check(!missingCustomer.succeeded() &&
              missingCustomer.status() == BookingShipmentStatus::CustomerNotFound &&
              missingCustomer.auditLogged(),
          "Missing Customer must be rejected with CustomerNotFound and audit failure");
    check(repo.getAllBookings().empty() && repo.getAllShipments().empty(),
          "No Booking/Shipment should be persisted when Customer is missing");

    const BookingShipmentResult missingLine = service.createBookingAndShipment(
        "NVDH", "CUST-01", "LINE-404", "ROUTE-01", cutOff, sampleCargoItems());
    check(!missingLine.succeeded() &&
              missingLine.status() == BookingShipmentStatus::TransportNotFound,
          "Missing ShippingLine must return TransportNotFound");

    const BookingShipmentResult missingRoute = service.createBookingAndShipment(
        "NVDH", "CUST-01", "LINE-01", "ROUTE-404", cutOff, sampleCargoItems());
    check(!missingRoute.succeeded() &&
              missingRoute.status() == BookingShipmentStatus::TransportNotFound,
          "Missing ShippingRoute must return TransportNotFound");

    const BookingShipmentResult mismatchedLineRoute = service.createBookingAndShipment(
        "NVDH", "CUST-01", "LINE-01", "ROUTE-02", cutOff, sampleCargoItems());
    check(!mismatchedLineRoute.succeeded() &&
              mismatchedLineRoute.status() == BookingShipmentStatus::InvalidInput,
          "ShippingLine not operating ShippingRoute must be rejected");

    const BookingShipmentResult emptyCargo = service.createBookingAndShipment(
        "NVDH", "CUST-01", "LINE-01", "ROUTE-01", cutOff, {});
    check(!emptyCargo.succeeded() && emptyCargo.status() == BookingShipmentStatus::InvalidInput,
          "Empty cargoItems must be rejected");

    const BookingShipmentResult badCutOffEqual = service.createBookingAndShipment(
        "NVDH", "CUST-01", "LINE-01", "ROUTE-01", clock.now(), sampleCargoItems());
    check(!badCutOffEqual.succeeded() &&
              badCutOffEqual.status() == BookingShipmentStatus::InvalidInput,
          "cutOffTime == bookingDate must be rejected");

    const BookingShipmentResult badCustomerIdSpace = service.createBookingAndShipment(
        "NVDH", "CUST 01", "LINE-01", "ROUTE-01", cutOff, sampleCargoItems());
    check(!badCustomerIdSpace.succeeded() &&
              badCustomerIdSpace.status() == BookingShipmentStatus::InvalidInput,
          "Identifier containing internal whitespace must be rejected via StringUtils rules");
}

// 3. Kiểm tra phân quyền Role (NVDH vs NVCT / sai mã / rỗng) và lỗi ghi AuditLog (EC-17).
void testRoleAuthorizationAndAuditFailure() {
    LocalBookingRepo repo;
    seedBaseMasterData(repo);

    FakeClock clock(DateTime(2026, 12, 20, 8, 0, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    BookingShipmentService service(repo, clock, auditLog);

    const DateTime cutOff(2026, 12, 25, 17, 0, 0);

    // NVCT bị từ chối tạo Booking + Shipment và ghi audit thất bại.
    const BookingShipmentResult nvctCreate = service.createBookingAndShipment(
        "NVCT", "CUST-01", "LINE-01", "ROUTE-01", cutOff, sampleCargoItems(), "CORR-NVCT-DENY");
    check(!nvctCreate.succeeded() &&
              nvctCreate.status() == BookingShipmentStatus::Unauthorized &&
              nvctCreate.auditLogged(),
          "NVCT must be unauthorized to create Booking/Shipment");
    const auto nvctLogs = logger.findByCorrelationId("CORR-NVCT-DENY");
    check(nvctLogs.size() == 1 && !nvctLogs[0].succeeded() && nvctLogs[0].roleCode() == "NVCT",
          "AuditLog must record NVCT denial");

    // Chuỗi vai trò sai chữ thường ("nvdh") hoặc rỗng phải bảo toàn rawRoleCode trong AuditLog.
    const BookingShipmentResult badRoleCreate = service.createBookingAndShipment(
        "nvdh", "CUST-01", "LINE-01", "ROUTE-01", cutOff, sampleCargoItems(), "CORR-BAD-ROLE");
    check(!badRoleCreate.succeeded() &&
              badRoleCreate.status() == BookingShipmentStatus::Unauthorized,
          "Lowercase 'nvdh' must be unauthorized");
    const auto badRoleLogs = logger.findByCorrelationId("CORR-BAD-ROLE");
    check(badRoleLogs.size() == 1 && !badRoleLogs[0].succeeded() &&
              badRoleLogs[0].roleCode() == "nvdh",
          "AuditLog must preserve rawRoleCode 'nvdh'");

    // Tạo hợp lệ để kiểm tra từ chối quyền trên các thao tác ghi khác.
    const BookingShipmentResult ok = service.createBookingAndShipment(
        "NVDH", "CUST-01", "LINE-01", "ROUTE-01", cutOff, sampleCargoItems());
    check(ok.succeeded(), "Setup booking must succeed");
    const std::string id = *ok.bookingId();

    check(service.assignContainer("NVCT", id, "CONT-01").status() ==
              BookingShipmentStatus::Unauthorized,
          "NVCT must not assignContainer");
    check(service.advanceShipmentStatus("NVCT", id, ShipmentStatus::InTransit).status() ==
              BookingShipmentStatus::Unauthorized,
          "NVCT must not advanceShipmentStatus");
    check(service.cancelBookingAndShipment("NVCT", id, Money(100000)).status() ==
              BookingShipmentStatus::Unauthorized,
          "NVCT must not cancelBookingAndShipment");
    check(service.recordSurcharge("NVCT", id, SurchargeType::THC, Money(200000)).status() ==
              BookingShipmentStatus::Unauthorized,
          "NVCT must not recordSurcharge (enum)");
    check(service.recordSurcharge("", id, "THC", Money(200000)).status() ==
              BookingShipmentStatus::Unauthorized,
          "Empty role must not recordSurcharge (string)");
    check(service.findBookingAndShipment("INVALID", id).status() ==
              BookingShipmentStatus::Unauthorized,
          "Invalid role must be rejected on findBookingAndShipment");
    check(service.listBookings("INVALID").status() == BookingShipmentStatus::Unauthorized,
          "Invalid role must be rejected on listBookings");
    check(service.listShipments("INVALID").status() == BookingShipmentStatus::Unauthorized,
          "Invalid role must be rejected on listShipments");

    // EC-17: ghi AuditLog thất bại không bao giờ được báo succeeded() == true.
    logger.setFailNextAppend(true);
    const BookingShipmentResult auditFail = service.createBookingAndShipment(
        "NVDH", "CUST-01", "LINE-01", "ROUTE-01", cutOff, sampleCargoItems(), "CORR-EC17");
    check(!auditFail.succeeded() &&
              auditFail.status() == BookingShipmentStatus::AuditLogFailed &&
              !auditFail.auditLogged(),
          "EC-17: audit append failure must return AuditLogFailed and succeeded() == false");
}

// 4. Gắn container, Undo AllocateContainerCommand và chuyển trạng thái Shipment hợp lệ/không hợp lệ.
void testContainerAssignmentAndShipmentLifecycle() {
    LocalBookingRepo repo;
    seedBaseMasterData(repo);

    FakeClock clock(DateTime(2026, 12, 20, 8, 0, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    UndoService undoService(repo, auditLog);
    BookingShipmentService service(repo, clock, auditLog, nullptr, &undoService);

    const DateTime cutOff(2026, 12, 25, 17, 0, 0);
    const BookingShipmentResult created = service.createBookingAndShipment(
        "NVDH", "CUST-01", "LINE-01", "ROUTE-01", cutOff, sampleCargoItems());
    check(created.succeeded(), "Create booking/shipment should succeed");
    const std::string id = *created.bookingId();

    // Chưa gắn container -> không được chuyển sang InTransit.
    const BookingShipmentResult noContTransit =
        service.advanceShipmentStatus("NVDH", id, ShipmentStatus::InTransit);
    check(!noContTransit.succeeded() &&
              noContTransit.status() == BookingShipmentStatus::InvalidStateTransition,
          "Cannot advance to InTransit without assigned container");

    // Gắn container không tồn tại / OutOfService -> từ chối.
    check(service.assignContainer("NVDH", id, "CONT-404").status() ==
              BookingShipmentStatus::ContainerNotFound,
          "Missing container must return ContainerNotFound");
    check(service.assignContainer("NVDH", id, "CONT-OOS").status() ==
              BookingShipmentStatus::InvalidStateTransition,
          "OutOfService container must be rejected");

    // Gắn CONT-01 thành công và kiểm chứng UndoService hoàn tác nguyên tử.
    const BookingShipmentResult assigned = service.assignContainer("NVDH", id, "CONT-01");
    check(assigned.succeeded() &&
              assigned.shipment()->getContainerId() == std::optional<std::string>("CONT-01"),
          "Container CONT-01 should be assigned");
    check(repo.findContainerById("CONT-01")->isInUse() &&
              repo.findContainerById("CONT-01")->getShipmentId() == id,
          "Container CONT-01 must transition to InUse linked to Shipment");
    check(undoService.pendingCount(Role::NVDH) == 1,
          "UndoService must register AllocateContainerCommand");

    const auto undoAssign = undoService.undoLast("NVDH", "CORR-UNDO-ASSIGN");
    check(undoAssign.succeeded(), "Undo AllocateContainerCommand must succeed");
    check(!repo.findShipmentById(id)->getContainerId().has_value() &&
              repo.findContainerById("CONT-01")->isAvailable(),
          "Undo must atomically detach Shipment and release Container");

    // Gắn lại CONT-01 và chạy hết vòng đời hợp lệ.
    check(service.assignContainer("NVDH", id, "CONT-01").succeeded(),
          "Re-assigning CONT-01 after undo should succeed");

    // Từ chối nhảy bước (BookingIssued -> ArrivedAtPort) và truyền Cancelled vào advanceShipmentStatus.
    check(service.advanceShipmentStatus("NVDH", id, ShipmentStatus::ArrivedAtPort).status() ==
              BookingShipmentStatus::InvalidStateTransition,
          "Skipping InTransit must be rejected");
    check(service.advanceShipmentStatus("NVDH", id, ShipmentStatus::Cancelled).status() ==
              BookingShipmentStatus::InvalidStateTransition,
          "advanceShipmentStatus(Cancelled) must be rejected");

    // BookingIssued -> InTransit
    clock.advanceHours(4);
    const BookingShipmentResult inTransit =
        service.advanceShipmentStatus("NVDH", id, ShipmentStatus::InTransit);
    check(inTransit.succeeded() &&
              inTransit.shipment()->getStatus() == ShipmentStatus::InTransit &&
              inTransit.shipment()->getDepartedAt() == std::optional<DateTime>(clock.now()),
          "Transition to InTransit should succeed and record departedAt");

    // Không thể hủy khi đã InTransit.
    check(service.cancelBookingAndShipment("NVDH", id, Money(500000)).status() ==
              BookingShipmentStatus::InvalidStateTransition,
          "Cannot cancel Shipment once InTransit");

    // Lùi bước (InTransit -> BookingIssued) bị từ chối.
    check(service.advanceShipmentStatus("NVDH", id, ShipmentStatus::BookingIssued).status() ==
              BookingShipmentStatus::InvalidStateTransition,
          "Backtracking status must be rejected");

    // InTransit -> ArrivedAtPort
    clock.advanceDays(3);
    const BookingShipmentResult arrived =
        service.advanceShipmentStatus("NVDH", id, ShipmentStatus::ArrivedAtPort);
    check(arrived.succeeded() &&
              arrived.shipment()->getStatus() == ShipmentStatus::ArrivedAtPort &&
              arrived.shipment()->getArrivedAt() == std::optional<DateTime>(clock.now()),
          "Transition to ArrivedAtPort should succeed and record arrivedAt");

    // ArrivedAtPort -> Completed (tự động thu hồi container về Available theo C-19).
    clock.advanceDays(2);
    const BookingShipmentResult completed =
        service.advanceShipmentStatus("NVDH", id, ShipmentStatus::Completed);
    check(completed.succeeded() &&
              completed.shipment()->getStatus() == ShipmentStatus::Completed &&
              completed.shipment()->getCompletedAt() == std::optional<DateTime>(clock.now()) &&
              !completed.shipment()->getContainerId().has_value(),
          "Transition to Completed must succeed and detach container");
    check(repo.findContainerById("CONT-01")->isAvailable() &&
              repo.findContainerById("CONT-01")->getShipmentId().empty(),
          "Container CONT-01 must be automatically released to Available on Completed");

    // Đã ở trạng thái kết thúc Completed -> từ chối mọi chuyển trạng thái tiếp theo.
    check(service.advanceShipmentStatus("NVDH", id, ShipmentStatus::Completed).status() ==
              BookingShipmentStatus::InvalidStateTransition,
          "Terminal Completed Shipment must reject further transitions");
}

// 5. Hủy đồng bộ Booking + Shipment (kèm thu hồi container & đồng bộ CustomerOperation).
void testCancelBookingAndShipment() {
    LocalBookingRepo repo;
    seedBaseMasterData(repo);

    FakeClock clock(DateTime(2026, 12, 20, 8, 0, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    CustomerOperationService opService(repo, auditLog);
    BookingShipmentService service(repo, clock, auditLog, &opService);

    const DateTime cutOff(2026, 12, 25, 17, 0, 0);
    const BookingShipmentResult created = service.createBookingAndShipment(
        "NVDH", "CUST-01", "LINE-01", "ROUTE-01", cutOff, sampleCargoItems());
    const std::string id = *created.bookingId();
    check(service.assignContainer("NVDH", id, "CONT-02").succeeded(),
          "Assign CONT-02 before cancel should succeed");

    // Phí hủy == 0 bị từ chối.
    check(service.cancelBookingAndShipment("NVDH", id, Money(0)).status() ==
              BookingShipmentStatus::InvalidInput,
          "Cancellation fee of 0 must be rejected");

    // Hủy hợp lệ khi đang BookingIssued.
    clock.advanceHours(2);
    const BookingShipmentResult cancelled = service.cancelBookingAndShipment(
        "NVDH", id, Money(1200000), "CORR-CANCEL-1");
    check(cancelled.succeeded(), "Cancel Booking + Shipment should succeed");
    check(cancelled.booking()->getStatus() == BookingStatus::Cancelled,
          "Booking must become Cancelled");
    check(cancelled.shipment()->getStatus() == ShipmentStatus::Cancelled &&
              cancelled.shipment()->getCancellationFee() == std::optional<Money>(Money(1200000)) &&
              cancelled.shipment()->getCancelledAt() == std::optional<DateTime>(clock.now()) &&
              !cancelled.shipment()->getContainerId().has_value(),
          "Shipment must become Cancelled with fee, timestamp, and detached container");
    check(repo.findContainerById("CONT-02")->isAvailable(),
          "Assigned container must be released to Available upon cancellation");
    check(repo.findCustomerOperationById(id)->getStatus() ==
              CustomerOperationStatus::CancelledPendingDebitNote,
          "CustomerOperation must transition to CancelledPendingDebitNote");

    const auto cancelLogs = logger.findByCorrelationId("CORR-CANCEL-1");
    check(cancelLogs.size() == 1 && cancelLogs[0].succeeded() &&
              cancelLogs[0].affectedObjects().size() == 4,
          "Cancel AuditLogEntry must capture Booking, Shipment, Container, CustomerOperation");

    // Hủy lần 2 bị từ chối an toàn (EC-4).
    check(service.cancelBookingAndShipment("NVDH", id, Money(1200000)).status() ==
              BookingShipmentStatus::InvalidStateTransition,
          "Cancelling an already Cancelled Booking/Shipment must be rejected");

    // Không được ghi phụ phí lên lô hàng đã Cancelled.
    check(service.recordSurcharge("NVDH", id, SurchargeType::THC, Money(300000)).status() ==
              BookingShipmentStatus::InvalidStateTransition,
          "Cannot record surcharge on a Cancelled Shipment");
}

// 6. Ghi nhận phụ phí SurchargeRecord theo SSOT SurchargeType & Undo RecordSurchargeCommand.
void testRecordSurchargeSsotAndUndo() {
    LocalBookingRepo repo;
    seedBaseMasterData(repo);

    FakeClock clock(DateTime(2026, 12, 20, 8, 0, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    UndoService undoService(repo, auditLog);
    BookingShipmentService service(repo, clock, auditLog, nullptr, &undoService);

    const DateTime cutOff(2026, 12, 25, 17, 0, 0);
    const std::string id = *service.createBookingAndShipment(
        "NVDH", "CUST-01", "LINE-01", "ROUTE-01", cutOff, sampleCargoItems()).bookingId();

    // Ghi hợp lệ cả 3 loại phụ phí trong SSOT (enum và string code).
    clock.advanceMinutes(30);
    const BookingShipmentResult thc = service.recordSurcharge(
        "NVDH", id, SurchargeType::THC, Money(1500000), std::optional<std::string>("  Phi xep do  "));
    check(thc.succeeded() && thc.shipment()->getSurcharges().size() == 1 &&
              thc.shipment()->getSurcharges()[0].getSurchargeType() == SurchargeType::THC &&
              thc.shipment()->getSurcharges()[0].getDescription() ==
                  std::optional<std::string>("Phi xep do"),
          "THC surcharge must be recorded with trimmed description");

    const BookingShipmentResult seal = service.recordSurcharge(
        "NVDH", id, "SealFee", Money(250000), std::nullopt);
    check(seal.succeeded() && seal.shipment()->getSurcharges().size() == 2,
          "SealFee via string code must be recorded");

    const BookingShipmentResult bol = service.recordSurcharge(
        "NVDH", id, "BillOfLadingFee", Money(400000), std::optional<std::string>("   "));
    check(bol.succeeded() && bol.shipment()->getSurcharges().size() == 3 &&
              !bol.shipment()->getSurcharges()[2].getDescription().has_value(),
          "BillOfLadingFee with whitespace-only description must normalize to nullopt");

    // Hoàn tác phụ phí gần nhất (BillOfLadingFee) qua UndoService.
    check(undoService.pendingCount(Role::NVDH) == 3,
          "UndoService should hold 3 RecordSurchargeCommand items");
    const auto undoBol = undoService.undoLast("NVDH", "CORR-UNDO-SURCHARGE");
    check(undoBol.succeeded(), "Undo RecordSurchargeCommand must succeed");
    check(repo.findShipmentById(id)->getSurcharges().size() == 2,
          "BillOfLadingFee must be removed after undo");

    // Từ chối trùng loại phụ phí.
    check(service.recordSurcharge("NVDH", id, SurchargeType::THC, Money(1500000)).status() ==
              BookingShipmentStatus::InvalidStateTransition,
          "Duplicate SurchargeType must be rejected");

    // Từ chối DEM/DET/CancellationFee/Other/sai hoa thường/enum ngoài dải (SSOT).
    check(service.recordSurcharge("NVDH", id, "DEM", Money(500000)).status() ==
              BookingShipmentStatus::InvalidInput,
          "DEM must be rejected by SurchargeType SSOT");
    check(service.recordSurcharge("NVDH", id, "DET", Money(500000)).status() ==
              BookingShipmentStatus::InvalidInput,
          "DET must be rejected by SurchargeType SSOT");
    check(service.recordSurcharge("NVDH", id, "CancellationFee", Money(500000)).status() ==
              BookingShipmentStatus::InvalidInput,
          "CancellationFee must be rejected by SurchargeType SSOT");
    check(service.recordSurcharge("NVDH", id, "Other", Money(500000)).status() ==
              BookingShipmentStatus::InvalidInput,
          "Other must be rejected by SurchargeType SSOT");
    check(service.recordSurcharge("NVDH", id, "thc", Money(500000)).status() ==
              BookingShipmentStatus::InvalidInput,
          "Case-mismatched 'thc' must be rejected by SurchargeType SSOT");
    check(service.recordSurcharge("NVDH", id, static_cast<SurchargeType>(99), Money(500000))
                  .status() == BookingShipmentStatus::InvalidInput,
          "Out-of-range SurchargeType enum must be rejected");

    // Từ chối amount == 0.
    check(service.recordSurcharge("NVDH", id, SurchargeType::BillOfLadingFee, Money(0)).status() ==
              BookingShipmentStatus::InvalidInput,
          "Zero surcharge amount must be rejected");

    // Khi đã có DebitNote cho Shipment -> chặn ghi thêm phụ phí và chặn hủy.
    repo.addDebitNote(std::make_unique<DebitNote>(
        "DN-0001",
        id,
        clock.now(),
        std::vector<DebitNoteFeeItem>{DebitNoteFeeItem("FREIGHT", "Cuoc van tai", Money(10000000))}));
    check(service.recordSurcharge("NVDH", id, SurchargeType::BillOfLadingFee, Money(400000))
                  .status() == BookingShipmentStatus::InvalidStateTransition,
          "Cannot record surcharge when DebitNote already exists");
    check(service.cancelBookingAndShipment("NVDH", id, Money(500000)).status() ==
              BookingShipmentStatus::InvalidStateTransition,
          "Cannot cancel Booking/Shipment when DebitNote already exists");
}

// 7. Đảm bảo tính nguyên tử và rollback sạch với TransactionScope khi có lỗi lưu trữ / đồng bộ.
void testTransactionScopeRollbackOnFailure() {
    LocalBookingRepo repo;
    seedBaseMasterData(repo);

    FakeClock clock(DateTime(2026, 12, 20, 8, 0, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    CustomerOperationService opService(repo, auditLog);
    UndoService undoService(repo, auditLog);
    BookingShipmentService service(repo, clock, auditLog, &opService, &undoService);

    const DateTime cutOff(2026, 12, 25, 17, 0, 0);

    // 7a. Lỗi giữa giao dịch ở bước saveShipment (sau khi saveBooking đã chạy) -> rollback cả Booking.
    repo.setFailOnSaveShipment(true);
    const BookingShipmentResult failMidCreate = service.createBookingAndShipment(
        "NVDH", "CUST-01", "LINE-01", "ROUTE-01", cutOff, sampleCargoItems(), "CORR-RB-MID");
    check(!failMidCreate.succeeded() &&
              failMidCreate.status() == BookingShipmentStatus::PersistenceFailed &&
              failMidCreate.auditLogged(),
          "Mid-transaction saveShipment failure must return PersistenceFailed and log audit");
    check(!repo.isInTransaction(), "Transaction must be closed after rollback");
    check(repo.getAllBookings().empty() &&
              repo.getAllShipments().empty() &&
              repo.getAllCustomerOperations().empty(),
          "Rollback must wipe partially saved Booking so nothing is left behind");
    repo.setFailOnSaveShipment(false);

    // 7b. Lỗi ở bước commit() khi tạo -> rollback cả Booking, Shipment và CustomerOperation.
    repo.setFailOnCommit(true);
    const BookingShipmentResult failCommitCreate = service.createBookingAndShipment(
        "NVDH", "CUST-01", "LINE-01", "ROUTE-01", cutOff, sampleCargoItems(), "CORR-RB-COMMIT");
    check(!failCommitCreate.succeeded() &&
              failCommitCreate.status() == BookingShipmentStatus::PersistenceFailed,
          "Commit failure on create must return PersistenceFailed");
    check(!repo.isInTransaction(), "Transaction must be closed after commit failure rollback");
    check(repo.getAllBookings().empty() &&
              repo.getAllShipments().empty() &&
              repo.getAllCustomerOperations().empty(),
          "Rollback after commit failure must restore empty repository");
    repo.setFailOnCommit(false);

    // Tạo thành công 1 cặp để kiểm tra rollback ở assignContainer và cancelBookingAndShipment.
    const std::string id = *service.createBookingAndShipment(
        "NVDH", "CUST-01", "LINE-01", "ROUTE-01", cutOff, sampleCargoItems()).bookingId();

    // 7c. Lỗi commit() khi gắn container -> rollback cả Shipment & Container, không đăng ký Undo.
    repo.setFailOnCommit(true);
    const BookingShipmentResult failAssign = service.assignContainer("NVDH", id, "CONT-01");
    check(!failAssign.succeeded() &&
              failAssign.status() == BookingShipmentStatus::PersistenceFailed,
          "Commit failure on assignContainer must return PersistenceFailed");
    check(!repo.findShipmentById(id)->getContainerId().has_value() &&
              repo.findContainerById("CONT-01")->isAvailable() &&
              undoService.pendingCount(Role::NVDH) == 0,
          "Rollback on assignContainer must keep Shipment/Container unchanged and not push Undo");
    repo.setFailOnCommit(false);

    // Gắn thành công rồi ép lỗi commit() khi hủy -> rollback cả Booking, Shipment, Container, Operation.
    check(service.assignContainer("NVDH", id, "CONT-01").succeeded(),
          "Assign CONT-01 should succeed");
    repo.setFailOnCommit(true);
    const BookingShipmentResult failCancel =
        service.cancelBookingAndShipment("NVDH", id, Money(900000));
    check(!failCancel.succeeded() &&
              failCancel.status() == BookingShipmentStatus::PersistenceFailed,
          "Commit failure on cancel must return PersistenceFailed");
    check(repo.findBookingById(id)->getStatus() == BookingStatus::Issued &&
              repo.findShipmentById(id)->getStatus() == ShipmentStatus::BookingIssued &&
              repo.findShipmentById(id)->getContainerId() == std::optional<std::string>("CONT-01") &&
              repo.findContainerById("CONT-01")->isInUse() &&
              repo.findCustomerOperationById(id)->getStatus() == CustomerOperationStatus::InProgress,
          "Rollback on cancel must restore Booking, Shipment, Container, and CustomerOperation");
    repo.setFailOnCommit(false);

    // 7d. Đồng bộ CustomerOperationService thất bại bên trong transaction -> rollback Booking & Shipment.
    // Trước hết kiểm chứng P3-03: generateUniqueBookingShipmentId() bỏ qua BKG-0002 nếu đã có DebitNote trỏ tới BKG-0002.
    DebitNote draftDn("DN-DRAFT-2", "BKG-0002", clock.now(),
                      {DebitNoteFeeItem("FREIGHT", "Cuoc", Money(1000000))});
    repo.addDebitNote(std::make_unique<DebitNote>(
        draftDn.createIssuedSnapshot("DN-ISSUED-2", clock.now())));

    const BookingShipmentResult skipDebitNoteId = service.createBookingAndShipment(
        "NVDH", "CUST-01", "LINE-01", "ROUTE-01", cutOff, sampleCargoItems(), "CORR-SKIP-DN-ID");
    check(skipDebitNoteId.succeeded() &&
              skipDebitNoteId.bookingId() == std::optional<std::string>("BKG-0003"),
          "P3-03: generateUniqueBookingShipmentId must skip IDs referenced by existing DebitNotes");

    // Giả lập CustomerOperationService từ chối bên trong giao dịch -> rollback Booking & Shipment BKG-0004.
    repo.setSimulateExistingOperationInTx(true);
    const BookingShipmentResult syncFailCreate = service.createBookingAndShipment(
        "NVDH", "CUST-01", "LINE-01", "ROUTE-01", cutOff, sampleCargoItems(), "CORR-SYNC-RB");
    repo.setSimulateExistingOperationInTx(false);
    check(!syncFailCreate.succeeded() &&
              syncFailCreate.status() == BookingShipmentStatus::DataInconsistency,
          "CustomerOperation sync rejection must fail createBookingAndShipment");
    check(!repo.isInTransaction(), "Transaction must be rolled back on CustomerOperation sync failure");
    check(!repo.existsBooking("BKG-0004") &&
              !repo.existsShipment("BKG-0004") &&
              !repo.existsCustomerOperation("BKG-0004"),
          "Booking and Shipment BKG-0004 must be rolled back when CustomerOperation sync fails");
}

// Stub IAuditLogger hỗ trợ ném std::runtime_error để kiểm thử bảo vệ ngoại lệ hậu commit (P1-14).
class ThrowingAuditLogger final : public IAuditLogger {
public:
    void setThrowOnNextAppend(bool shouldThrow) noexcept { throwOnNextAppend_ = shouldThrow; }

    bool append(const AuditLogEntry& entry) override {
        if (throwOnNextAppend_) {
            throwOnNextAppend_ = false;
            throw std::runtime_error("Simulated audit logger I/O exception");
        }
        entries_.push_back(entry);
        return true;
    }

    std::vector<AuditLogEntry> readAll() const override { return entries_; }

    std::vector<AuditLogEntry> findByCorrelationId(
        const std::string& correlationId) const override {
        std::vector<AuditLogEntry> out;
        for (const auto& e : entries_) {
            if (e.correlationId() == correlationId) {
                out.push_back(e);
            }
        }
        return out;
    }

    std::vector<AuditLogEntry> findByObjectId(const std::string& objectId) const override {
        std::vector<AuditLogEntry> out;
        for (const auto& e : entries_) {
            for (const auto& obj : e.affectedObjects()) {
                if (obj.objectId() == objectId) {
                    out.push_back(e);
                    break;
                }
            }
        }
        return out;
    }

private:
    bool throwOnNextAppend_ = false;
    std::vector<AuditLogEntry> entries_;
};

// 8. P1-14: Bảo vệ ngoại lệ hậu scope.commit() trên toàn bộ thao tác ghi của BookingShipmentService.
void testPostCommitAuditExceptionHandling() {
    LocalBookingRepo repo;
    seedBaseMasterData(repo);

    FakeClock clock(DateTime(2026, 12, 20, 8, 0, 0));
    ThrowingAuditLogger logger;
    AuditLog auditLog(clock, logger);
    CustomerOperationService opService(repo, auditLog);
    UndoService undoService(repo, auditLog);
    BookingShipmentService service(repo, clock, auditLog, &opService, &undoService);

    const DateTime cutOff(2026, 12, 25, 17, 0, 0);

    // 8a. createBookingAndShipment: append() ném std::runtime_error sau commit().
    logger.setThrowOnNextAppend(true);
    const BookingShipmentResult createRes = service.createBookingAndShipment(
        "NVDH", "CUST-01", "LINE-01", "ROUTE-01", cutOff, sampleCargoItems(), "CORR-POST-CREATE");
    check(!createRes.succeeded() &&
              createRes.status() == BookingShipmentStatus::AuditLogFailed &&
              !createRes.auditLogged() &&
              createRes.bookingId() == std::optional<std::string>("BKG-0001"),
          "P1-14: createBookingAndShipment catches post-commit audit exception and returns AuditLogFailed");
    check(repo.existsBooking("BKG-0001") &&
              repo.existsShipment("BKG-0001") &&
              repo.existsCustomerOperation("BKG-0001"),
          "P1-14: createBookingAndShipment data remains committed in repository");

    // 8b. assignContainer: append() ném std::runtime_error sau commit().
    logger.setThrowOnNextAppend(true);
    const BookingShipmentResult assignRes =
        service.assignContainer("NVDH", "BKG-0001", "CONT-01", "CORR-POST-ASSIGN");
    check(!assignRes.succeeded() &&
              assignRes.status() == BookingShipmentStatus::AuditLogFailed &&
              !assignRes.auditLogged(),
          "P1-14: assignContainer catches post-commit audit exception and returns AuditLogFailed");
    check(repo.findShipmentById("BKG-0001")->getContainerId() ==
                  std::optional<std::string>("CONT-01") &&
              repo.findContainerById("CONT-01")->isInUse(),
          "P1-14: assignContainer data remains committed in repository");
    check(undoService.pendingCount(Role::NVDH) == 1,
          "DRY-01: assignContainer still registers UndoCommand independently of post-commit AuditLog exception");

    // 8c. recordSurcharge: append() ném std::runtime_error sau commit().
    logger.setThrowOnNextAppend(true);
    const BookingShipmentResult surRes = service.recordSurcharge(
        "NVDH", "BKG-0001", SurchargeType::THC, Money(500000), std::nullopt, "CORR-POST-SUR");
    check(!surRes.succeeded() &&
              surRes.status() == BookingShipmentStatus::AuditLogFailed &&
              !surRes.auditLogged(),
          "P1-14: recordSurcharge catches post-commit audit exception and returns AuditLogFailed");
    check(repo.findShipmentById("BKG-0001")->getSurcharges().size() == 1,
          "P1-14: recordSurcharge data remains committed in repository");
    check(undoService.pendingCount(Role::NVDH) == 2,
          "DRY-01: recordSurcharge still registers UndoCommand independently of post-commit AuditLog exception");

    // 8d. advanceShipmentStatus: append() ném std::runtime_error sau commit().
    clock.advanceHours(2);
    logger.setThrowOnNextAppend(true);
    const BookingShipmentResult advRes = service.advanceShipmentStatus(
        "NVDH", "BKG-0001", ShipmentStatus::InTransit, "CORR-POST-ADV");
    check(!advRes.succeeded() &&
              advRes.status() == BookingShipmentStatus::AuditLogFailed &&
              !advRes.auditLogged(),
          "P1-14: advanceShipmentStatus catches post-commit audit exception and returns AuditLogFailed");
    check(repo.findShipmentById("BKG-0001")->getStatus() == ShipmentStatus::InTransit,
          "P1-14: advanceShipmentStatus data remains committed in repository");

    // 8e. cancelBookingAndShipment: tạo BKG-0002 rồi ép append() ném std::runtime_error sau commit().
    const BookingShipmentResult created2 = service.createBookingAndShipment(
        "NVDH", "CUST-01", "LINE-01", "ROUTE-01", cutOff, sampleCargoItems(), "CORR-SETUP-CANCEL");
    check(created2.succeeded() && created2.bookingId() == std::optional<std::string>("BKG-0002"),
          "P1-14 setup: BKG-0002 created");
    logger.setThrowOnNextAppend(true);
    const BookingShipmentResult cancelRes = service.cancelBookingAndShipment(
        "NVDH", "BKG-0002", Money(300000), "CORR-POST-CANCEL");
    check(!cancelRes.succeeded() &&
              cancelRes.status() == BookingShipmentStatus::AuditLogFailed &&
              !cancelRes.auditLogged(),
          "P1-14: cancelBookingAndShipment catches post-commit audit exception and returns AuditLogFailed");
    check(repo.findBookingById("BKG-0002")->getStatus() == BookingStatus::Cancelled &&
              repo.findShipmentById("BKG-0002")->getStatus() == ShipmentStatus::Cancelled &&
              repo.findCustomerOperationById("BKG-0002")->getStatus() ==
                  CustomerOperationStatus::CancelledPendingDebitNote,
          "P1-14: cancelBookingAndShipment data remains committed in repository");
}

// 9. P1-14: Chặn tràn tổng giá trị CargoItem (> INT64_MAX) sạch sẽ + ghi AuditLog từ chối.
void testCargoTotalOverflowRejectedCleanly() {
    LocalBookingRepo repo;
    seedBaseMasterData(repo);

    FakeClock clock(DateTime(2026, 12, 20, 8, 0, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    CustomerOperationService opService(repo, auditLog);
    BookingShipmentService service(repo, clock, auditLog, &opService);

    const DateTime cutOff(2026, 12, 25, 17, 0, 0);
    const std::int64_t kMax = std::numeric_limits<std::int64_t>::max();

    const std::vector<CargoItem> overflowItems = {
        CargoItem("Hang A", Money(kMax)),
        CargoItem("Hang B", Money(1))
    };

    const BookingShipmentResult res = service.createBookingAndShipment(
        "NVDH", "CUST-01", "LINE-01", "ROUTE-01", cutOff, overflowItems, "CORR-CARGO-OVF");
    check(!res.succeeded() &&
              res.status() == BookingShipmentStatus::InvalidInput &&
              res.auditLogged(),
          "P1-14: cargo total overflow must return InvalidInput cleanly with auditLogged");
    check(repo.getAllBookings().empty() &&
              repo.getAllShipments().empty() &&
              repo.getAllCustomerOperations().empty(),
          "P1-14: cargo total overflow must not modify repository");
    const auto ovfLogs = logger.findByCorrelationId("CORR-CARGO-OVF");
    check(ovfLogs.size() == 1 && !ovfLogs[0].succeeded() &&
              ovfLogs[0].actionKind() == AuditActionKind::Reject,
          "P1-14: cargo total overflow must record rejection entry in AuditLog");

    // Kiểm tra thêm ca tràn từ 3 phần tử cộng dồn.
    const std::vector<CargoItem> overflowThree = {
        CargoItem("Hang 1", Money(kMax / 2)),
        CargoItem("Hang 2", Money(kMax / 2)),
        CargoItem("Hang 3", Money(2))
    };
    const BookingShipmentResult res3 = service.createBookingAndShipment(
        "NVDH", "CUST-01", "LINE-01", "ROUTE-01", cutOff, overflowThree, "CORR-CARGO-OVF-3");
    check(!res3.succeeded() && res3.status() == BookingShipmentStatus::InvalidInput,
          "P1-14: 3-item cargo total overflow must also be rejected cleanly");
    check(repo.getAllBookings().empty(), "P1-14: repository remains empty after 3-item overflow");

    // Kiểm tra snapshotBooking an toàn khi hủy Booking cũ đã tồn tại sẵn trong repo có tổng tràn.
    repo.saveBooking(Booking("BKG-LEGACY-OVF", "CUST-01", "LINE-01", "ROUTE-01",
                             clock.now(), cutOff, overflowItems));
    repo.saveShipment(Shipment("BKG-LEGACY-OVF", "LINE-01", "ROUTE-01", clock.now()));
    repo.saveCustomerOperation(CustomerOperation("CUST-01", "BKG-LEGACY-OVF"));
    const BookingShipmentResult cancelLegacy = service.cancelBookingAndShipment(
        "NVDH", "BKG-LEGACY-OVF", Money(100000), "CORR-CANCEL-LEGACY-OVF");
    check(cancelLegacy.succeeded(),
          "P1-14: cancelBookingAndShipment must not crash in snapshotBooking on legacy overflowing Booking");
}

// Facet chèn dấu phẩy phân cách nghìn (vd. 1000 -> "1,000") để kiểm thử OPT-01/P2-NEW-01 độc lập OS.
class CommaGroupingFacet final : public std::numpunct<char> {
protected:
    char do_thousands_sep() const override { return ','; }
    std::string do_grouping() const override { return "\3"; }
};

struct GlobalLocaleGuard {
    std::locale previous;
    explicit GlobalLocaleGuard(const std::locale& next) : previous(std::locale::global(next)) {}
    ~GlobalLocaleGuard() { std::locale::global(previous); }
};

// 10. OPT-01 & OPT-02 (P2-NEW-01): Tự sinh mã >= 1000 bất biến locale và chỉ quét getAllDebitNotes() 1 lần.
void testGeneratedIdLocaleIndependenceAndSingleDebitNoteScan() {
    LocalBookingRepo repo;
    seedBaseMasterData(repo);

    FakeClock clock(DateTime(2026, 12, 20, 8, 0, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    BookingShipmentService service(repo, clock, auditLog);

    const DateTime cutOff(2026, 12, 25, 17, 0, 0);
    // Đặt sẵn BKG-0999 để lượt tạo kế tiếp bước qua ranh giới 1000.
    repo.saveBooking(Booking("BKG-0999", "CUST-01", "LINE-01", "ROUTE-01",
                             clock.now(), cutOff, {CargoItem("Gao", Money(100000))}));
    repo.saveShipment(Shipment("BKG-0999", "LINE-01", "ROUTE-01", clock.now()));

    {
        GlobalLocaleGuard localeGuard(std::locale(std::locale::classic(), new CommaGroupingFacet()));

        repo.resetDebitNoteScanCount();
        const BookingShipmentResult res1000 = service.createBookingAndShipment(
            "NVDH", "CUST-01", "LINE-01", "ROUTE-01", cutOff, sampleCargoItems(), "CORR-LOCALE-1000");
        check(res1000.succeeded() && res1000.bookingId() == std::optional<std::string>("BKG-1000"),
              "OPT-01/P2-NEW-01: ID at 1000 must be 'BKG-1000' without locale thousands separator");
        check(repo.debitNoteScanCount() == 1,
              "OPT-02: generateUniqueBookingShipmentId must call getAllDebitNotes() only once");

        repo.resetDebitNoteScanCount();
        const BookingShipmentResult res1001 = service.createBookingAndShipment(
            "NVDH", "CUST-01", "LINE-01", "ROUTE-01", cutOff, sampleCargoItems(), "CORR-LOCALE-1001");
        check(res1001.succeeded() && res1001.bookingId() == std::optional<std::string>("BKG-1001"),
              "OPT-01/P2-NEW-01: subsequent ID must advance cleanly to 'BKG-1001'");
        check(repo.debitNoteScanCount() == 1,
              "OPT-02: subsequent create must still call getAllDebitNotes() only once");
    }
}

// 11. DRY-02 (P2-NEW-04): Phát hiện lệch cặp Booking-Shipment (Cancelled hoặc shippingLineId/routeId).
void testBookingShipmentPairConsistencyChecks() {
    LocalBookingRepo repo;
    seedBaseMasterData(repo);

    FakeClock clock(DateTime(2026, 12, 20, 8, 0, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    BookingShipmentService service(repo, clock, auditLog);

    const DateTime cutOff(2026, 12, 25, 17, 0, 0);

    // 11a. Booking đã Cancelled nhưng Shipment vẫn BookingIssued -> mọi thao tác & find phải trả DataInconsistency.
    Booking cancelledBooking("BKG-MIS-STATUS", "CUST-01", "LINE-01", "ROUTE-01",
                             clock.now(), cutOff, sampleCargoItems());
    cancelledBooking.cancel();
    repo.saveBooking(cancelledBooking);
    repo.saveShipment(Shipment("BKG-MIS-STATUS", "LINE-01", "ROUTE-01", clock.now()));

    check(service.assignContainer("NVDH", "BKG-MIS-STATUS", "CONT-01").status() ==
              BookingShipmentStatus::DataInconsistency,
          "DRY-02/P2-NEW-04: assignContainer rejects Booking(Cancelled) + Shipment(BookingIssued)");
    check(service.advanceShipmentStatus("NVDH", "BKG-MIS-STATUS", ShipmentStatus::InTransit).status() ==
              BookingShipmentStatus::DataInconsistency,
          "DRY-02/P2-NEW-04: advanceShipmentStatus rejects Booking(Cancelled) + Shipment(BookingIssued)");
    check(service.recordSurcharge("NVDH", "BKG-MIS-STATUS", SurchargeType::THC, Money(100000)).status() ==
              BookingShipmentStatus::DataInconsistency,
          "DRY-02/P2-NEW-04: recordSurcharge rejects Booking(Cancelled) + Shipment(BookingIssued)");
    check(service.cancelBookingAndShipment("NVDH", "BKG-MIS-STATUS", Money(100000)).status() ==
              BookingShipmentStatus::DataInconsistency,
          "DRY-02/P2-NEW-04: cancelBookingAndShipment rejects mismatched Cancelled status pair");
    check(service.findBookingAndShipment("NVCT", "BKG-MIS-STATUS").status() ==
              BookingShipmentStatus::DataInconsistency,
          "DRY-02/P2-NEW-04: findBookingAndShipment reports DataInconsistency on status mismatch");

    // 11b. Lệch shippingLineId/routeId giữa Booking và Shipment -> DataInconsistency.
    repo.saveBooking(Booking("BKG-MIS-META", "CUST-01", "LINE-01", "ROUTE-01",
                             clock.now(), cutOff, sampleCargoItems()));
    repo.saveShipment(Shipment("BKG-MIS-META", "LINE-02", "ROUTE-02", clock.now()));

    check(service.assignContainer("NVDH", "BKG-MIS-META", "CONT-01").status() ==
              BookingShipmentStatus::DataInconsistency,
          "DRY-02/P2-NEW-04: assignContainer rejects Booking/Shipment line-route mismatch");
    check(service.advanceShipmentStatus("NVDH", "BKG-MIS-META", ShipmentStatus::InTransit).status() ==
              BookingShipmentStatus::DataInconsistency,
          "DRY-02/P2-NEW-04: advanceShipmentStatus rejects Booking/Shipment line-route mismatch");
    check(service.recordSurcharge("NVDH", "BKG-MIS-META", SurchargeType::THC, Money(100000)).status() ==
              BookingShipmentStatus::DataInconsistency,
          "DRY-02/P2-NEW-04: recordSurcharge rejects Booking/Shipment line-route mismatch");
    check(service.cancelBookingAndShipment("NVDH", "BKG-MIS-META", Money(100000)).status() ==
              BookingShipmentStatus::DataInconsistency,
          "DRY-02/P2-NEW-04: cancelBookingAndShipment rejects Booking/Shipment line-route mismatch");
    check(service.findBookingAndShipment("NVDH", "BKG-MIS-META").status() ==
              BookingShipmentStatus::DataInconsistency,
          "DRY-02/P2-NEW-04: findBookingAndShipment reports DataInconsistency on metadata mismatch");
}

} // namespace

int main() {
    testCreateBookingAndShipmentSyncIdAndQueries();
    testValidationMissingCustomerAndInvalidInput();
    testRoleAuthorizationAndAuditFailure();
    testContainerAssignmentAndShipmentLifecycle();
    testCancelBookingAndShipment();
    testRecordSurchargeSsotAndUndo();
    testTransactionScopeRollbackOnFailure();
    testPostCommitAuditExceptionHandling();
    testCargoTotalOverflowRejectedCleanly();
    testGeneratedIdLocaleIndependenceAndSingleDebitNoteScan();
    testBookingShipmentPairConsistencyChecks();

    if (gFailures > 0) {
        std::cerr << "BookingShipmentServiceTest FAILED with " << gFailures << " failure(s).\n";
        return EXIT_FAILURE;
    }
    std::cout << "BookingShipmentServiceTest PASSED.\n";
    return EXIT_SUCCESS;
}
