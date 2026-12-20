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
#include "domain/fees/DemDetTier.h"
#include "domain/fees/Money.h"
#include "domain/fees/Tariff.h"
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
using logistics::CancellationRate;
using logistics::CargoItem;
using logistics::Container;
using logistics::ContainerListResult;
using logistics::ContainerStatus;
using logistics::Customer;
using logistics::CustomerOperation;
using logistics::CustomerOperationService;
using logistics::CustomerOperationStatus;
using logistics::DateTime;
using logistics::DebitNote;
using logistics::DebitNoteFeeItem;
using logistics::DemDetTier;
using logistics::FakeAuditLogger;
using logistics::FakeClock;
using logistics::IAuditLogger;
using logistics::IClock;
using logistics::IDataRepository;
using logistics::Money;
using logistics::RawCargoItemInput;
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
static_assert(std::is_invocable_v<decltype(&BookingShipmentService::cancelBookingAndShipment),
                                  BookingShipmentService&,
                                  const std::string&,
                                  const std::string&,
                                  const std::string&>,
              "Q1/C-25: cancelBookingAndShipment must not accept manual Money parameter");
static_assert(!std::is_invocable_v<decltype(&BookingShipmentService::cancelBookingAndShipment),
                                   BookingShipmentService&,
                                   const std::string&,
                                   const std::string&,
                                   const Money&>,
              "Q1/C-21A: manual cancellationFee Money parameter must be removed at compile time");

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

    void clearTariffs() { tariffs_.clear(); }
    void clearContainers() { containers_.clear(); }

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
        snapshot_->tariffs = tariffs_;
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
        tariffs_ = snapshot_->tariffs;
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

    // Tariff (dùng trực tiếp cho tra cứu phí hủy & phụ phí trong BookingShipmentService)
    Tariff* findTariffById(const std::string&) override { return nullptr; }
    const Tariff* findTariffById(const std::string&) const override { return nullptr; }
    bool existsTariff(const std::string&) const override { return false; }
    std::vector<const Tariff*> getAllTariffs() const override {
        std::vector<const Tariff*> out;
        out.reserve(tariffs_.size());
        for (const auto& tariff : tariffs_) {
            out.push_back(&tariff);
        }
        return out;
    }
    void saveTariff(const Tariff& tariff) override { tariffs_.push_back(tariff); }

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
        std::vector<Tariff> tariffs;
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
    std::vector<Tariff> tariffs_;
    std::unique_ptr<Snapshot> snapshot_;
};

int gFailures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        ++gFailures;
        std::cerr << "[FAIL] " << message << '\n';
    }
}

Tariff makeDefaultTariff(
    const std::string& lineId = "LINE-01",
    const std::string& routeId = "ROUTE-01",
    const DateTime& effectiveFrom = DateTime(2026, 1, 1, 0, 0, 0),
    const DateTime& effectiveTo = DateTime(2027, 1, 1, 0, 0, 0),
    std::map<SurchargeType, Money> surchargeRates = {
        {SurchargeType::THC, Money(1500000)},
        {SurchargeType::SealFee, Money(250000)},
        {SurchargeType::BillOfLadingFee, Money(400000)}
    },
    std::vector<CancellationRate> cancellationRates = {
        CancellationRate{0, Money(1500000)},
        CancellationRate{24, Money(500000)}
    }) {
    return Tariff(lineId,
                  routeId,
                  effectiveFrom,
                  effectiveTo,
                  Money(12000000),
                  3,
                  3,
                  std::vector<DemDetTier>{},
                  std::vector<DemDetTier>{},
                  std::move(surchargeRates),
                  std::move(cancellationRates));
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
    repo.saveTariff(makeDefaultTariff());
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
    check(service.cancelBookingAndShipment("NVCT", id).status() ==
              BookingShipmentStatus::Unauthorized,
          "NVCT must not cancelBookingAndShipment");
    check(service.recordSurcharge("NVCT", id, SurchargeType::THC).status() ==
              BookingShipmentStatus::Unauthorized,
          "NVCT must not recordSurcharge (enum)");
    check(service.recordSurcharge("", id, "THC").status() ==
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

    // Gắn CONT-01 thành công và kiểm chứng C-17 + UndoService hoàn tác nguyên tử.
    const BookingShipmentResult assigned = service.assignContainer("NVDH", id, "CONT-01");
    check(assigned.succeeded() &&
              assigned.shipment()->getContainerId() == std::optional<std::string>("CONT-01"),
          "Container CONT-01 should be assigned");
    check(repo.findContainerById("CONT-01")->isInUse() &&
              repo.findContainerById("CONT-01")->getShipmentId() == id &&
              repo.findContainerById("CONT-01")->getShippingRouteId() == "ROUTE-01",
          "C-17: Container CONT-01 must transition to InUse with matching routeId and shipmentId");
    check(undoService.pendingCount(Role::NVDH) == 1,
          "UndoService must register AllocateContainerCommand");

    const auto undoAssign = undoService.undoLast("NVDH", "CORR-UNDO-ASSIGN");
    check(undoAssign.succeeded(), "Undo AllocateContainerCommand must succeed");
    check(!repo.findShipmentById(id)->getContainerId().has_value() &&
              repo.findContainerById("CONT-01")->isAvailable() &&
              repo.findContainerById("CONT-01")->getShippingRouteId().empty(),
          "Undo must atomically detach Shipment and release Container with empty routeId");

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
              inTransit.shipment()->getDepartedAt() == std::optional<DateTime>(clock.now()) &&
              !inTransit.nvctNotification().has_value(),
          "Transition to InTransit should succeed without NVCT notification");

    // Không thể hủy khi đã InTransit.
    check(service.cancelBookingAndShipment("NVDH", id).status() ==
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
              arrived.shipment()->getArrivedAt() == std::optional<DateTime>(clock.now()) &&
              !arrived.nvctNotification().has_value(),
          "Transition to ArrivedAtPort should succeed without NVCT notification");

    // ArrivedAtPort -> Completed (tự động thu hồi container về Available theo C-19, C-17 & phát thông báo NVCT Output-6).
    clock.advanceDays(2);
    const BookingShipmentResult completed =
        service.advanceShipmentStatus("NVDH", id, ShipmentStatus::Completed);
    check(completed.succeeded() &&
              completed.shipment()->getStatus() == ShipmentStatus::Completed &&
              completed.shipment()->getCompletedAt() == std::optional<DateTime>(clock.now()) &&
              !completed.shipment()->getContainerId().has_value() &&
              completed.nvctNotification().has_value(),
          "Transition to Completed must succeed, detach container, and emit NVCT notification (Output-6)");
    check(repo.findContainerById("CONT-01")->isAvailable() &&
              repo.findContainerById("CONT-01")->getShipmentId().empty() &&
              repo.findContainerById("CONT-01")->getShippingRouteId().empty(),
          "C-17/C-19: Container CONT-01 must be released to Available with empty route & shipment");

    // Đã ở trạng thái kết thúc Completed -> từ chối mọi chuyển trạng thái tiếp theo.
    check(service.advanceShipmentStatus("NVDH", id, ShipmentStatus::Completed).status() ==
              BookingShipmentStatus::InvalidStateTransition,
          "Terminal Completed Shipment must reject further transitions");
}

// 5. Hủy đồng bộ Booking + Shipment (tự tra Tariff theo mốc ranh giới giờ, thu hồi container, hủy chưa gắn container, C-19A/C-21A/C-25/EC-5).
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
    check(repo.findContainerById("CONT-02")->getShippingRouteId() == "ROUTE-01",
          "C-17: CONT-02 routeId matches shipment route while InUse");

    // C-19A / C-21A: Thiếu biểu phí hoặc biểu phí thiếu cancellationRates -> từ chối hủy và giữ nguyên dữ liệu!
    repo.clearTariffs();
    const BookingShipmentResult noTariffCancel =
        service.cancelBookingAndShipment("NVDH", id, "CORR-CANCEL-NO-TARIFF");
    check(!noTariffCancel.succeeded() &&
              noTariffCancel.status() == BookingShipmentStatus::TariffNotFound &&
              noTariffCancel.auditLogged(),
          "C-19A/C-21A: cancel without Tariff must return TariffNotFound and log audit");
    check(repo.findBookingById(id)->getStatus() == BookingStatus::Issued &&
              repo.findShipmentById(id)->getStatus() == ShipmentStatus::BookingIssued &&
              repo.findContainerById("CONT-02")->isInUse() &&
              repo.findCustomerOperationById(id)->getStatus() == CustomerOperationStatus::InProgress,
          "C-19A: failed cancel without Tariff must keep Booking/Shipment/Container/Operation intact");

    // Biểu phí tồn tại nhưng thiếu cấu hình cancellationRates -> TariffNotFound.
    repo.saveTariff(makeDefaultTariff("LINE-01", "ROUTE-01",
                                      DateTime(2026, 1, 1, 0, 0, 0),
                                      DateTime(2027, 1, 1, 0, 0, 0),
                                      {{SurchargeType::THC, Money(1500000)}},
                                      {}));
    check(service.cancelBookingAndShipment("NVDH", id, "CORR-CANCEL-NO-RATES").status() ==
              BookingShipmentStatus::TariffNotFound,
          "C-19A/C-21A: Tariff missing cancellationRates must return TariffNotFound");

    // Biểu phí hết hiệu lực -> TariffNotFound.
    repo.clearTariffs();
    repo.saveTariff(makeDefaultTariff("LINE-01", "ROUTE-01",
                                      DateTime(2025, 1, 1, 0, 0, 0),
                                      DateTime(2026, 1, 1, 0, 0, 0)));
    check(service.cancelBookingAndShipment("NVDH", id, "CORR-CANCEL-EXPIRED-TARIFF").status() ==
              BookingShipmentStatus::TariffNotFound,
          "C-21A: expired Tariff must return TariffNotFound");

    // Hai biểu phí chồng lấp hiệu lực (mơ hồ) -> TariffNotFound.
    repo.clearTariffs();
    repo.saveTariff(makeDefaultTariff());
    repo.saveTariff(makeDefaultTariff());
    check(service.cancelBookingAndShipment("NVDH", id, "CORR-CANCEL-AMBIGUOUS").status() ==
              BookingShipmentStatus::TariffNotFound,
          "C-21A: overlapping active Tariffs must be rejected as TariffNotFound");

    // Khôi phục đúng 1 biểu phí duy nhất và hủy đúng mốc ranh giới 24h00m00s trước cắt máng (EC-5 -> bậc sớm 500,000).
    repo.clearTariffs();
    repo.saveTariff(makeDefaultTariff());
    clock.setNow(DateTime(2026, 12, 24, 17, 0, 0));
    const BookingShipmentResult cancelled = service.cancelBookingAndShipment(
        "NVDH", id, "CORR-CANCEL-1");
    check(cancelled.succeeded(), "Cancel Booking + Shipment at exact 24h boundary should succeed");
    check(cancelled.booking()->getStatus() == BookingStatus::Cancelled,
          "Booking must become Cancelled");
    check(cancelled.shipment()->getStatus() == ShipmentStatus::Cancelled &&
              cancelled.shipment()->getCancellationFee() == std::optional<Money>(Money(500000)) &&
              cancelled.shipment()->getCancelledAt() == std::optional<DateTime>(clock.now()) &&
              !cancelled.shipment()->getContainerId().has_value() &&
              cancelled.nvctNotification().has_value(),
          "EC-5/C-25/Output-6: exact 24h boundary uses 500000 tier, detaches container, emits NVCT notification");
    check(repo.findContainerById("CONT-02")->isAvailable() &&
              repo.findContainerById("CONT-02")->getShippingRouteId().empty(),
          "C-17/C-19: Assigned container must be released to Available with empty routeId upon cancellation");
    check(repo.findCustomerOperationById(id)->getStatus() ==
              CustomerOperationStatus::CancelledPendingDebitNote,
          "CustomerOperation must transition to CancelledPendingDebitNote");

    const auto cancelLogs = logger.findByCorrelationId("CORR-CANCEL-1");
    check(cancelLogs.size() == 1 && cancelLogs[0].succeeded() &&
              cancelLogs[0].affectedObjects().size() == 4,
          "Cancel AuditLogEntry must capture Booking, Shipment, Container, CustomerOperation");

    // EC-5: Hủy Booking CHƯA gắn container tại 23h59m59s trước cắt máng (bậc muộn 1,500,000) -> vẫn thành công, 3 đối tượng AuditLog.
    clock.setNow(DateTime(2026, 12, 20, 8, 0, 0));
    const std::string idNoCont = *service.createBookingAndShipment(
        "NVDH", "CUST-01", "LINE-01", "ROUTE-01", cutOff, sampleCargoItems()).bookingId();
    clock.setNow(DateTime(2026, 12, 24, 17, 0, 1)); // 23h59m59s trước cutOff
    const BookingShipmentResult cancelNoCont =
        service.cancelBookingAndShipment("NVDH", idNoCont, "CORR-CANCEL-NOCONT");
    check(cancelNoCont.succeeded() &&
              cancelNoCont.shipment()->getCancellationFee() == std::optional<Money>(Money(1500000)) &&
              cancelNoCont.nvctNotification().has_value(),
          "EC-5/C-25: cancel without container at 23h59m59s before cutOff succeeds with 1500000 late tier");
    const auto noContLogs = logger.findByCorrelationId("CORR-CANCEL-NOCONT");
    check(noContLogs.size() == 1 && noContLogs[0].succeeded() &&
              noContLogs[0].affectedObjects().size() == 3,
          "EC-5: cancel without container logs 3 affected objects (Booking, Shipment, CustomerOperation)");

    // Hủy lần 2 bị từ chối an toàn (EC-4).
    check(service.cancelBookingAndShipment("NVDH", id).status() ==
              BookingShipmentStatus::InvalidStateTransition,
          "Cancelling an already Cancelled Booking/Shipment must be rejected");

    // Không được ghi phụ phí lên lô hàng đã Cancelled.
    check(service.recordSurcharge("NVDH", id, SurchargeType::THC).status() ==
              BookingShipmentStatus::InvalidStateTransition,
          "Cannot record surcharge on a Cancelled Shipment");
}

// 6. Ghi nhận phụ phí SurchargeRecord theo SSOT + tự tra Tariff (C-21A/C-24/MC3), EC-9 & Undo RecordSurchargeCommand.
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

    // EC-9: Ghi phụ phí lên Shipment không tồn tại -> BookingOrShipmentNotFound + AuditLog.
    const BookingShipmentResult missingShipSur =
        service.recordSurcharge("NVDH", "BKG-404", SurchargeType::THC, std::nullopt, "CORR-EC9-404");
    check(!missingShipSur.succeeded() &&
              missingShipSur.status() == BookingShipmentStatus::BookingOrShipmentNotFound &&
              missingShipSur.auditLogged(),
          "EC-9: recordSurcharge on nonexistent shipment returns BookingOrShipmentNotFound + AuditLog");

    // Ghi hợp lệ cả 3 loại phụ phí trong SSOT (enum và string code), tự động lấy đơn giá từ Tariff.
    clock.advanceMinutes(30);
    const BookingShipmentResult thc = service.recordSurcharge(
        "NVDH", id, SurchargeType::THC, std::optional<std::string>("  Phi xep do  "));
    check(thc.succeeded() && thc.shipment()->getSurcharges().size() == 1 &&
              thc.shipment()->getSurcharges()[0].getSurchargeType() == SurchargeType::THC &&
              thc.shipment()->getSurcharges()[0].getAmount() == Money(1500000) &&
              thc.shipment()->getSurcharges()[0].getDescription() ==
                  std::optional<std::string>("Phi xep do"),
          "C-24: THC surcharge auto-resolved to 1500000 from Tariff with trimmed description");

    // MC3: Chuyển sang chu kỳ biểu phí mới có mức SealFee khác (350,000) -> hệ thống tự thích ứng theo IClock!
    repo.clearTariffs();
    repo.saveTariff(makeDefaultTariff("LINE-01", "ROUTE-01",
                                      DateTime(2026, 1, 1, 0, 0, 0),
                                      DateTime(2026, 12, 21, 0, 0, 0)));
    repo.saveTariff(makeDefaultTariff("LINE-01", "ROUTE-01",
                                      DateTime(2026, 12, 21, 0, 0, 0),
                                      DateTime(2027, 1, 1, 0, 0, 0),
                                      {
                                          {SurchargeType::THC, Money(1800000)},
                                          {SurchargeType::SealFee, Money(350000)},
                                          {SurchargeType::BillOfLadingFee, Money(450000)}
                                      }));
    clock.setNow(DateTime(2026, 12, 21, 9, 0, 0));

    const BookingShipmentResult seal = service.recordSurcharge(
        "NVDH", id, "SealFee", std::nullopt);
    check(seal.succeeded() && seal.shipment()->getSurcharges().size() == 2 &&
              seal.shipment()->getSurcharges()[1].getAmount() == Money(350000),
          "MC3/C-24: SealFee adapts automatically to new Tariff effective period (350000)");

    const BookingShipmentResult bol = service.recordSurcharge(
        "NVDH", id, "BillOfLadingFee", std::optional<std::string>("   "));
    check(bol.succeeded() && bol.shipment()->getSurcharges().size() == 3 &&
              bol.shipment()->getSurcharges()[2].getAmount() == Money(450000) &&
              !bol.shipment()->getSurcharges()[2].getDescription().has_value(),
          "BillOfLadingFee auto-resolved to 450000 and whitespace description normalized to nullopt");

    // Hoàn tác phụ phí gần nhất (BillOfLadingFee) qua UndoService.
    check(undoService.pendingCount(Role::NVDH) == 3,
          "UndoService should hold 3 RecordSurchargeCommand items");
    const auto undoBol = undoService.undoLast("NVDH", "CORR-UNDO-SURCHARGE");
    check(undoBol.succeeded(), "Undo RecordSurchargeCommand must succeed");
    check(repo.findShipmentById(id)->getSurcharges().size() == 2,
          "BillOfLadingFee must be removed after undo");

    // Từ chối trùng loại phụ phí.
    check(service.recordSurcharge("NVDH", id, SurchargeType::THC).status() ==
              BookingShipmentStatus::InvalidStateTransition,
          "Duplicate SurchargeType must be rejected");

    // C-21A / C-24: Biểu phí thiếu loại phụ phí BillOfLadingFee hoặc thiếu hoàn toàn -> TariffNotFound.
    repo.clearTariffs();
    repo.saveTariff(makeDefaultTariff("LINE-01", "ROUTE-01",
                                      DateTime(2026, 1, 1, 0, 0, 0),
                                      DateTime(2027, 1, 1, 0, 0, 0),
                                      {{SurchargeType::THC, Money(1500000)}}));
    check(service.recordSurcharge("NVDH", id, SurchargeType::BillOfLadingFee).status() ==
              BookingShipmentStatus::TariffNotFound,
          "C-21A/C-24: Tariff missing BillOfLadingFee rate must return TariffNotFound");

    repo.clearTariffs();
    check(service.recordSurcharge("NVDH", id, SurchargeType::BillOfLadingFee).status() ==
              BookingShipmentStatus::TariffNotFound,
          "C-21A/C-24: missing Tariff must return TariffNotFound");
    repo.saveTariff(makeDefaultTariff());

    // Từ chối DEM/DET/CancellationFee/Other/sai hoa thường/enum ngoài dải (SSOT).
    check(service.recordSurcharge("NVDH", id, "DEM").status() ==
              BookingShipmentStatus::InvalidInput,
          "DEM must be rejected by SurchargeType SSOT");
    check(service.recordSurcharge("NVDH", id, "DET").status() ==
              BookingShipmentStatus::InvalidInput,
          "DET must be rejected by SurchargeType SSOT");
    check(service.recordSurcharge("NVDH", id, "CancellationFee").status() ==
              BookingShipmentStatus::InvalidInput,
          "CancellationFee must be rejected by SurchargeType SSOT");
    check(service.recordSurcharge("NVDH", id, "Other").status() ==
              BookingShipmentStatus::InvalidInput,
          "Other must be rejected by SurchargeType SSOT");
    check(service.recordSurcharge("NVDH", id, "thc").status() ==
              BookingShipmentStatus::InvalidInput,
          "Case-mismatched 'thc' must be rejected by SurchargeType SSOT");
    check(service.recordSurcharge("NVDH", id, static_cast<SurchargeType>(99)).status() ==
              BookingShipmentStatus::InvalidInput,
          "Out-of-range SurchargeType enum must be rejected");

    // EC-9: Khi đã có Draft DebitNote cho Shipment -> chặn ghi thêm phụ phí và chặn hủy.
    repo.addDebitNote(std::make_unique<DebitNote>(
        "DN-0001",
        id,
        clock.now(),
        std::vector<DebitNoteFeeItem>{DebitNoteFeeItem("FREIGHT", "Cuoc van tai", Money(10000000))}));
    check(service.recordSurcharge("NVDH", id, SurchargeType::BillOfLadingFee).status() ==
              BookingShipmentStatus::InvalidStateTransition,
          "C-24/EC-9: Cannot record surcharge when Draft DebitNote already exists");
    check(service.cancelBookingAndShipment("NVDH", id).status() ==
              BookingShipmentStatus::InvalidStateTransition,
          "Cannot cancel Booking/Shipment when Draft DebitNote already exists");

    // EC-9: Khi đã có Issued DebitNote cho Shipment -> chặn ghi thêm phụ phí và chặn hủy.
    const std::string idIssuedDn = *service.createBookingAndShipment(
        "NVDH", "CUST-01", "LINE-01", "ROUTE-01", cutOff, sampleCargoItems()).bookingId();
    DebitNote draft2("DN-DRF-2", idIssuedDn, clock.now(),
                     {DebitNoteFeeItem("FREIGHT", "Cuoc van tai", Money(10000000))});
    repo.addDebitNote(std::make_unique<DebitNote>(
        draft2.createIssuedSnapshot("DN-ISS-2", clock.now())));
    check(service.recordSurcharge("NVDH", idIssuedDn, SurchargeType::THC).status() ==
              BookingShipmentStatus::InvalidStateTransition,
          "EC-9: Cannot record surcharge when Issued DebitNote already exists");
    check(service.cancelBookingAndShipment("NVDH", idIssuedDn).status() ==
              BookingShipmentStatus::InvalidStateTransition,
          "Cannot cancel Booking/Shipment when Issued DebitNote already exists");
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
        service.cancelBookingAndShipment("NVDH", id);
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
        "NVDH", "BKG-0001", SurchargeType::THC, std::nullopt, "CORR-POST-SUR");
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
        "NVDH", "BKG-0002", "CORR-POST-CANCEL");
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
        "NVDH", "BKG-LEGACY-OVF", "CORR-CANCEL-LEGACY-OVF");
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
    check(service.recordSurcharge("NVDH", "BKG-MIS-STATUS", SurchargeType::THC).status() ==
              BookingShipmentStatus::DataInconsistency,
          "DRY-02/P2-NEW-04: recordSurcharge rejects Booking(Cancelled) + Shipment(BookingIssued)");
    check(service.cancelBookingAndShipment("NVDH", "BKG-MIS-STATUS").status() ==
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
    check(service.recordSurcharge("NVDH", "BKG-MIS-META", SurchargeType::THC).status() ==
              BookingShipmentStatus::DataInconsistency,
          "DRY-02/P2-NEW-04: recordSurcharge rejects Booking/Shipment line-route mismatch");
    check(service.cancelBookingAndShipment("NVDH", "BKG-MIS-META").status() ==
              BookingShipmentStatus::DataInconsistency,
          "DRY-02/P2-NEW-04: cancelBookingAndShipment rejects Booking/Shipment line-route mismatch");
    check(service.findBookingAndShipment("NVDH", "BKG-MIS-META").status() ==
              BookingShipmentStatus::DataInconsistency,
          "DRY-02/P2-NEW-04: findBookingAndShipment reports DataInconsistency on metadata mismatch");
}

// 12. EC-7 (hết Container sẵn sàng + thứ tự kiểm tra), 3 nhánh EC-6 còn lại và listContainers (Output-2).
void testContainerPoolExhaustionEc7AndAssignEdgeCasesEc6() {
    LocalBookingRepo repo;
    seedBaseMasterData(repo);

    FakeClock clock(DateTime(2026, 12, 20, 8, 0, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    BookingShipmentService service(repo, clock, auditLog);

    const DateTime cutOff(2026, 12, 25, 17, 0, 0);
    const std::string id1 = *service.createBookingAndShipment(
        "NVDH", "CUST-01", "LINE-01", "ROUTE-01", cutOff, sampleCargoItems()).bookingId();
    const std::string id2 = *service.createBookingAndShipment(
        "NVDH", "CUST-01", "LINE-01", "ROUTE-01", cutOff, sampleCargoItems()).bookingId();
    const std::string id3 = *service.createBookingAndShipment(
        "NVDH", "CUST-01", "LINE-01", "ROUTE-01", cutOff, sampleCargoItems()).bookingId();

    // Output-2: listContainers sắp xếp tăng dần theo containerId cho NVDH & NVCT; sai vai trò bị từ chối.
    const ContainerListResult listNvct = service.listContainers("NVCT");
    check(listNvct.succeeded() && listNvct.containers().size() == 3 &&
              listNvct.containers()[0].getContainerId() == "CONT-01" &&
              listNvct.containers()[1].getContainerId() == "CONT-02" &&
              listNvct.containers()[2].getContainerId() == "CONT-OOS",
          "Output-2: listContainers returns containers sorted ascending by containerId");
    check(service.listContainers("INVALID").status() == BookingShipmentStatus::Unauthorized,
          "listContainers rejects invalid role");

    // EC-6 nhánh 1: 2 lô tranh cùng CONT-01 (khi CONT-02 vẫn Available).
    check(service.assignContainer("NVDH", id1, "CONT-01").succeeded(),
          "Assign CONT-01 to id1 succeeds");
    check(service.assignContainer("NVDH", id2, "CONT-01").status() ==
              BookingShipmentStatus::InvalidStateTransition,
          "EC-6: competing shipment for InUse CONT-01 rejected with InvalidStateTransition");

    // EC-6 nhánh 2: gán thêm CONT-02 cho lô id1 đã có CONT-01.
    check(service.assignContainer("NVDH", id1, "CONT-02").status() ==
              BookingShipmentStatus::InvalidStateTransition,
          "EC-6: assigning second container to shipment that already has one rejected");

    // EC-6 nhánh 3: gán CONT-02 cho lô đã InTransit / Cancelled / Completed.
    clock.advanceHours(1);
    check(service.advanceShipmentStatus("NVDH", id1, ShipmentStatus::InTransit).succeeded(),
          "Advance id1 to InTransit");
    check(service.assignContainer("NVDH", id1, "CONT-02").status() ==
              BookingShipmentStatus::InvalidStateTransition,
          "EC-6: assigning container to InTransit shipment rejected");

    clock.advanceDays(1);
    check(service.advanceShipmentStatus("NVDH", id1, ShipmentStatus::ArrivedAtPort).succeeded(),
          "Advance id1 to ArrivedAtPort");
    clock.advanceDays(1);
    check(service.advanceShipmentStatus("NVDH", id1, ShipmentStatus::Completed).succeeded(),
          "Advance id1 to Completed");
    check(service.assignContainer("NVDH", id1, "CONT-02").status() ==
              BookingShipmentStatus::InvalidStateTransition,
          "EC-6: assigning container to Completed shipment rejected");

    check(service.cancelBookingAndShipment("NVDH", id2).succeeded(), "Cancel id2");
    check(service.assignContainer("NVDH", id2, "CONT-02").status() ==
              BookingShipmentStatus::InvalidStateTransition,
          "EC-6: assigning container to Cancelled shipment rejected");

    // EC-7: Hết toàn bộ Container Available trong bãi (chỉ còn OutOfService / InUse) -> NoAvailableContainer + AuditLog.
    repo.saveContainer(Container("CONT-01", ContainerStatus::OutOfService));
    repo.saveContainer(Container("CONT-02", ContainerStatus::OutOfService));

    // Ràng buộc 3: Quyền, tồn tại cặp, trạng thái BookingIssued, đã có container, đã có DebitNote PHẢI được kiểm tra TRƯỚC EC-7!
    check(service.assignContainer("NVCT", id3, "CONT-01").status() ==
              BookingShipmentStatus::Unauthorized,
          "Constraint-3: Unauthorized takes precedence over NoAvailableContainer");
    check(service.assignContainer("NVDH", "BKG-404", "CONT-01").status() ==
              BookingShipmentStatus::BookingOrShipmentNotFound,
          "Constraint-3: BookingOrShipmentNotFound takes precedence over NoAvailableContainer");
    check(service.assignContainer("NVDH", id1, "CONT-01").status() ==
              BookingShipmentStatus::InvalidStateTransition,
          "Constraint-3: non-BookingIssued state takes precedence over NoAvailableContainer");

    const BookingShipmentResult noAvail =
        service.assignContainer("NVDH", id3, "CONT-01", "CORR-EC7-NONE");
    check(!noAvail.succeeded() &&
              noAvail.status() == BookingShipmentStatus::NoAvailableContainer &&
              noAvail.auditLogged(),
          "EC-7: exhausted container pool returns NoAvailableContainer with AuditLog");
    check(repo.findShipmentById(id3)->getStatus() == ShipmentStatus::BookingIssued &&
              !repo.findShipmentById(id3)->getContainerId().has_value(),
          "EC-7: shipment remains BookingIssued without container");
    const auto ec7Logs = logger.findByCorrelationId("CORR-EC7-NONE");
    check(ec7Logs.size() == 1 && !ec7Logs[0].succeeded() &&
              !ec7Logs[0].affectedObjects().empty() &&
              !ec7Logs[0].affectedObjects()[0].beforeValue().empty() &&
              ec7Logs[0].affectedObjects()[0].beforeValue() ==
                  ec7Logs[0].affectedObjects()[0].afterValue(),
          "C-46/EC-7: NoAvailableContainer logs before == after snapshot of existing Shipment");

    // Bãi trống hoàn toàn (0 container) -> cũng trả NoAvailableContainer.
    repo.clearContainers();
    check(service.assignContainer("NVDH", id3, "CONT-01", "CORR-EC7-EMPTY").status() ==
              BookingShipmentStatus::NoAvailableContainer,
          "EC-7: completely empty container yard returns NoAvailableContainer");

    // Khi đã có DebitNote -> InvalidStateTransition vẫn ưu tiên trước NoAvailableContainer.
    repo.addDebitNote(std::make_unique<DebitNote>(
        "DN-EC7", id3, clock.now(),
        std::vector<DebitNoteFeeItem>{DebitNoteFeeItem("FREIGHT", "Cuoc", Money(1000000))}));
    check(service.assignContainer("NVDH", id3, "CONT-01").status() ==
              BookingShipmentStatus::InvalidStateTransition,
          "Constraint-3: existing DebitNote takes precedence over NoAvailableContainer");
}

class ThrowingClock final : public IClock {
public:
    DateTime now() const override {
        throw std::runtime_error("Simulated clock failure (EC-3)");
    }
};

// 13. Overload dữ liệu thô (P1-2), EC-1 (cutOff < bookingDate), EC-2, EC-8 và EC-3 (mốc thời gian lùi & IClock lỗi).
void testRawOverloadsAndTimelineClockSafetyEc1Ec2Ec3Ec8() {
    LocalBookingRepo repo;
    seedBaseMasterData(repo);

    FakeClock clock(DateTime(2026, 12, 20, 8, 0, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    BookingShipmentService service(repo, clock, auditLog);

    // EC-1: cutOffTime < bookingDate -> InvalidInput + AuditLog.
    const BookingShipmentResult pastCutOff = service.createBookingAndShipment(
        "NVDH", "CUST-01", "LINE-01", "ROUTE-01",
        DateTime(2026, 12, 19, 8, 0, 0), sampleCargoItems(), "CORR-PAST-CUTOFF");
    check(!pastCutOff.succeeded() &&
              pastCutOff.status() == BookingShipmentStatus::InvalidInput &&
              pastCutOff.auditLogged(),
          "EC-1: cutOffTime < bookingDate rejected with AuditLog");

    // Overload thô createBookingAndShipment: kiểm tra quyền NVDH trước cả lỗi cutOff/cargo (EC-16).
    const BookingShipmentResult rawUnauth = service.createBookingAndShipment(
        "NVCT", "CUST-01", "LINE-01", "ROUTE-01", "bad-date", {}, "CORR-RAW-UNAUTH");
    check(rawUnauth.status() == BookingShipmentStatus::Unauthorized && rawUnauth.auditLogged(),
          "P1-2/EC-16: raw create checks NVDH role before date/cargo validation");

    check(service.createBookingAndShipment(
                     "NVDH", "CUST-01", "LINE-01", "ROUTE-01", "2026-02-30",
                     {RawCargoItemInput{"Gao", "1000"}}, "CORR-RAW-DATE")
                  .status() == BookingShipmentStatus::InvalidInput,
          "P1-2/EC-1: raw create rejects invalid cutOff string");
    check(service.createBookingAndShipment(
                     "NVDH", "CUST-01", "LINE-01", "ROUTE-01", "2026-12-25",
                     {}, "CORR-RAW-EMPTY")
                  .status() == BookingShipmentStatus::InvalidInput,
          "P1-2/EC-1: raw create rejects empty cargo list");
    check(service.createBookingAndShipment(
                     "NVDH", "CUST-01", "LINE-01", "ROUTE-01", "2026-12-25",
                     {RawCargoItemInput{"   ", "1000"}}, "CORR-RAW-BLANKNAME")
                  .status() == BookingShipmentStatus::InvalidInput,
          "P1-2/EC-1: raw create rejects blank productName");
    check(service.createBookingAndShipment(
                     "NVDH", "CUST-01", "LINE-01", "ROUTE-01", "2026-12-25",
                     {RawCargoItemInput{"Gao", "0"}}, "CORR-RAW-ZERO")
                  .status() == BookingShipmentStatus::InvalidInput,
          "P1-2/EC-8: raw create rejects zero amount");
    check(service.createBookingAndShipment(
                     "NVDH", "CUST-01", "LINE-01", "ROUTE-01", "2026-12-25",
                     {RawCargoItemInput{"Gao", "-500"}}, "CORR-RAW-NEG")
                  .status() == BookingShipmentStatus::InvalidInput,
          "P1-2/EC-8: raw create rejects negative amount");
    check(service.createBookingAndShipment(
                     "NVDH", "CUST-01", "LINE-01", "ROUTE-01", "2026-12-25",
                     {RawCargoItemInput{"Gao", "12abc"}}, "CORR-RAW-NONINT")
                  .status() == BookingShipmentStatus::InvalidInput,
          "P1-2/EC-8: raw create rejects non-integer amount");

    const BookingShipmentResult rawOk = service.createBookingAndShipment(
        "NVDH", "CUST-01", "LINE-01", "ROUTE-01", "2026-12-25 12:00:00",
        {RawCargoItemInput{"Gao ST25", "250000"}}, "CORR-RAW-OK");
    check(rawOk.succeeded() && rawOk.bookingId() == std::optional<std::string>("BKG-0001"),
          "P1-2: raw create succeeds with valid inputs");
    const std::string id = *rawOk.bookingId();
    check(service.assignContainer("NVDH", id, "CONT-01").succeeded(), "Assign CONT-01");

    // Overload thô advanceShipmentStatus: sai quyền trước -> Unauthorized; sai mã trạng thái -> InvalidInput + C-46.
    check(service.advanceShipmentStatus("NVCT", id, std::string_view("99"), "CORR-RAW-ADV-UNAUTH")
                  .status() == BookingShipmentStatus::Unauthorized,
          "P1-2/EC-16: raw advance checks NVDH role before status parsing");
    const BookingShipmentResult rawBadStat =
        service.advanceShipmentStatus("NVDH", id, std::string_view("99"), "CORR-RAW-ADV-BAD");
    check(rawBadStat.status() == BookingShipmentStatus::InvalidInput && rawBadStat.auditLogged(),
          "P1-2/EC-2: raw advance rejects invalid status string with AuditLog");
    const auto rawAdvLogs = logger.findByCorrelationId("CORR-RAW-ADV-BAD");
    check(rawAdvLogs.size() == 1 && !rawAdvLogs[0].affectedObjects().empty() &&
              !rawAdvLogs[0].affectedObjects()[0].beforeValue().empty() &&
              rawAdvLogs[0].affectedObjects()[0].beforeValue() ==
                  rawAdvLogs[0].affectedObjects()[0].afterValue(),
          "C-46: raw advance invalid status records before == after snapshot of Shipment");

    // EC-3: Đồng hồ lùi sớm hơn createdAt / departedAt / arrivedAt -> InvalidInput, giữ nguyên dữ liệu + AuditLog.
    clock.setNow(DateTime(2026, 12, 19, 8, 0, 0)); // < createdAt (2026-12-20 08:00:00)
    check(service.advanceShipmentStatus("NVDH", id, ShipmentStatus::InTransit, "CORR-EC3-ADV1")
                  .status() == BookingShipmentStatus::InvalidInput,
          "EC-3: departedAt < createdAt rejected");
    check(service.cancelBookingAndShipment("NVDH", id, "CORR-EC3-CANCEL").status() ==
              BookingShipmentStatus::InvalidInput,
          "EC-3: cancelledAt < createdAt rejected");
    check(service.recordSurcharge("NVDH", id, SurchargeType::THC, std::nullopt, "CORR-EC3-SUR")
                  .status() == BookingShipmentStatus::InvalidInput,
          "EC-3: surcharge recordedAt < createdAt rejected");

    clock.setNow(DateTime(2026, 12, 20, 12, 0, 0));
    check(service.advanceShipmentStatus("NVDH", id, std::string_view("InTransit")).succeeded(),
          "Raw advance to InTransit succeeds");
    clock.setNow(DateTime(2026, 12, 20, 11, 0, 0)); // < departedAt
    check(service.advanceShipmentStatus("NVDH", id, ShipmentStatus::ArrivedAtPort, "CORR-EC3-ADV2")
                  .status() == BookingShipmentStatus::InvalidInput,
          "EC-3: arrivedAt < departedAt rejected");

    clock.setNow(DateTime(2026, 12, 22, 12, 0, 0));
    check(service.advanceShipmentStatus("NVDH", id, ShipmentStatus::ArrivedAtPort).succeeded(),
          "Advance to ArrivedAtPort succeeds");
    clock.setNow(DateTime(2026, 12, 22, 11, 0, 0)); // < arrivedAt
    check(service.advanceShipmentStatus("NVDH", id, ShipmentStatus::Completed, "CORR-EC3-ADV3")
                  .status() == BookingShipmentStatus::InvalidInput,
          "EC-3: completedAt < arrivedAt rejected");

    // EC-3 (Ràng buộc 4): ThrowingClock trên cả 4 nghiệp vụ ghi — cả khi AuditLog dùng clock riêng lẫn dùng chung ThrowingClock!
    {
        LocalBookingRepo repo2;
        seedBaseMasterData(repo2);
        FakeClock workingClock(DateTime(2026, 12, 20, 8, 0, 0));
        FakeAuditLogger logger2;
        AuditLog workingAuditLog(workingClock, logger2);
        BookingShipmentService setupSvc(repo2, workingClock, workingAuditLog);
        const std::string bid = *setupSvc.createBookingAndShipment(
            "NVDH", "CUST-01", "LINE-01", "ROUTE-01",
            DateTime(2026, 12, 25, 12, 0, 0), sampleCargoItems()).bookingId();
        check(setupSvc.assignContainer("NVDH", bid, "CONT-01").succeeded(), "Setup CONT-01");

        ThrowingClock brokenClock;
        // 4a. Service dùng brokenClock, AuditLog dùng workingClock -> trả InvalidInput sạch + ghi AuditLog.
        BookingShipmentService svcSeparateAuditClock(repo2, brokenClock, workingAuditLog);
        check(svcSeparateAuditClock.createBookingAndShipment(
                  "NVDH", "CUST-01", "LINE-01", "ROUTE-01",
                  DateTime(2026, 12, 25, 12, 0, 0), sampleCargoItems(), "CORR-TC-1").status() ==
                  BookingShipmentStatus::InvalidInput,
              "EC-3/Constraint-4: ThrowingClock on create returns InvalidInput cleanly");
        check(svcSeparateAuditClock.advanceShipmentStatus(
                  "NVDH", bid, ShipmentStatus::InTransit, "CORR-TC-2").status() ==
                  BookingShipmentStatus::InvalidInput,
              "EC-3/Constraint-4: ThrowingClock on advance returns InvalidInput cleanly");
        check(svcSeparateAuditClock.cancelBookingAndShipment(
                  "NVDH", bid, "CORR-TC-3").status() == BookingShipmentStatus::InvalidInput,
              "EC-3/Constraint-4: ThrowingClock on cancel returns InvalidInput cleanly");
        check(svcSeparateAuditClock.recordSurcharge(
                  "NVDH", bid, SurchargeType::THC, std::nullopt, "CORR-TC-4").status() ==
                  BookingShipmentStatus::InvalidInput,
              "EC-3/Constraint-4: ThrowingClock on surcharge returns InvalidInput cleanly");
        check(logger2.findByCorrelationId("CORR-TC-1").size() == 1 &&
                  logger2.findByCorrelationId("CORR-TC-2").size() == 1 &&
                  logger2.findByCorrelationId("CORR-TC-3").size() == 1 &&
                  logger2.findByCorrelationId("CORR-TC-4").size() == 1,
              "EC-3: working AuditLog recorded all 4 ThrowingClock rejections");

        // 4b. Service và AuditLog dùng CHUNG brokenClock -> không để thoát ngoại lệ thứ 2, vẫn trả InvalidInput sạch!
        AuditLog brokenAuditLog(brokenClock, logger2);
        BookingShipmentService svcSharedBrokenClock(repo2, brokenClock, brokenAuditLog);
        check(svcSharedBrokenClock.createBookingAndShipment(
                  "NVDH", "CUST-01", "LINE-01", "ROUTE-01",
                  DateTime(2026, 12, 25, 12, 0, 0), sampleCargoItems(), "CORR-TC-SHARED-1").status() ==
                  BookingShipmentStatus::InvalidInput,
              "Constraint-4: shared ThrowingClock on create does not leak exception");
        check(svcSharedBrokenClock.advanceShipmentStatus(
                  "NVDH", bid, ShipmentStatus::InTransit, "CORR-TC-SHARED-2").status() ==
                  BookingShipmentStatus::InvalidInput,
              "Constraint-4: shared ThrowingClock on advance does not leak exception");
        check(svcSharedBrokenClock.cancelBookingAndShipment(
                  "NVDH", bid, "CORR-TC-SHARED-3").status() == BookingShipmentStatus::InvalidInput,
              "Constraint-4: shared ThrowingClock on cancel does not leak exception");
        check(svcSharedBrokenClock.recordSurcharge(
                  "NVDH", bid, SurchargeType::THC, std::nullopt, "CORR-TC-SHARED-4").status() ==
                  BookingShipmentStatus::InvalidInput,
              "Constraint-4: shared ThrowingClock on surcharge does not leak exception");
    }
}

// 14. EC1-18: Hủy Booking gặp lỗi đồng bộ CustomerOperationService -> rollback sạch Booking, Shipment & Container.
void testCancelRollbackOnCustomerOperationSyncFailureEc1_18() {
    LocalBookingRepo repo;
    seedBaseMasterData(repo);

    FakeClock clock(DateTime(2026, 12, 20, 8, 0, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    CustomerOperationService opService(repo, auditLog);

    // Tạo Booking + Shipment + gắn Container mà cố tình chưa có CustomerOperation trong kho.
    const DateTime cutOff(2026, 12, 25, 17, 0, 0);
    repo.saveBooking(Booking("BKG-EC1-18", "CUST-01", "LINE-01", "ROUTE-01",
                             clock.now(), cutOff, sampleCargoItems()));
    Shipment ship("BKG-EC1-18", "LINE-01", "ROUTE-01", clock.now());
    ship.assignContainer("CONT-01");
    repo.saveShipment(ship);
    Container cont("CONT-01", ContainerStatus::Available);
    cont.allocate("ROUTE-01", "BKG-EC1-18");
    repo.saveContainer(cont);

    BookingShipmentService service(repo, clock, auditLog, &opService);
    const BookingShipmentResult cancelFail =
        service.cancelBookingAndShipment("NVDH", "BKG-EC1-18", "CORR-EC1-18");
    check(!cancelFail.succeeded() &&
              cancelFail.status() == BookingShipmentStatus::DataInconsistency &&
              cancelFail.auditLogged(),
          "EC1-18: cancel must fail with DataInconsistency when CustomerOperation sync fails");
    check(!repo.isInTransaction(), "EC1-18: transaction closed after rollback");
    check(repo.findBookingById("BKG-EC1-18")->getStatus() == BookingStatus::Issued &&
              repo.findShipmentById("BKG-EC1-18")->getStatus() == ShipmentStatus::BookingIssued &&
              repo.findShipmentById("BKG-EC1-18")->getContainerId() ==
                  std::optional<std::string>("CONT-01") &&
              !repo.findShipmentById("BKG-EC1-18")->getCancellationFee().has_value() &&
              repo.findContainerById("CONT-01")->isInUse(),
          "EC1-18: rollback must restore Booking, Shipment, cancellationFee, and InUse Container");
    const auto logs = logger.findByCorrelationId("CORR-EC1-18");
    check(logs.size() == 1 && !logs[0].succeeded() && logs[0].affectedObjects().size() == 3,
          "EC1-18/C-46: rollback audit entry logs failed Booking, Shipment, Container objects");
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
    testContainerPoolExhaustionEc7AndAssignEdgeCasesEc6();
    testRawOverloadsAndTimelineClockSafetyEc1Ec2Ec3Ec8();
    testCancelRollbackOnCustomerOperationSyncFailureEc1_18();

    if (gFailures > 0) {
        std::cerr << "BookingShipmentServiceTest FAILED with " << gFailures << " failure(s).\n";
        return EXIT_FAILURE;
    }
    std::cout << "BookingShipmentServiceTest PASSED.\n";
    return EXIT_SUCCESS;
}
