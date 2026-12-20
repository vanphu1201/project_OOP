#include "domain/customer/CustomerOperationQueryService.h"

#include "domain/audit/AuditLog.h"
#include "domain/audit/AuditLogEntry.h"
#include "domain/booking/Booking.h"
#include "domain/booking/CargoItem.h"
#include "domain/booking/Shipment.h"
#include "domain/booking/ShipmentStatus.h"
#include "domain/common/DateTime.h"
#include "domain/customer/Customer.h"
#include "domain/customer/CustomerOperation.h"
#include "domain/customer/CustomerOperationQueryResult.h"
#include "domain/customer/CustomerOperationQueryStatus.h"
#include "domain/customer/CustomerOperationStatus.h"
#include "domain/documents/DebitNote.h"
#include "domain/fees/Money.h"
#include "domain/interfaces/IAuditLogger.h"
#include "domain/interfaces/IDataRepository.h"
#include "domain/transport/Container.h"
#include "fakes/FakeAuditLogger.h"
#include "fakes/FakeClock.h"

#include <cstdlib>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <unordered_map>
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
using logistics::CustomerOperationQueryResult;
using logistics::CustomerOperationQueryService;
using logistics::CustomerOperationQueryStatus;
using logistics::CustomerOperationStatus;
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

// Kiểm tra ở mức biên dịch: cấm Copy/Move và nhận const IDataRepository& + AuditLog&.
static_assert(!std::is_default_constructible_v<CustomerOperationQueryService>,
              "CustomerOperationQueryService must not be default-constructible");
static_assert(!std::is_copy_constructible_v<CustomerOperationQueryService>,
              "CustomerOperationQueryService must not be copy-constructible");
static_assert(!std::is_copy_assignable_v<CustomerOperationQueryService>,
              "CustomerOperationQueryService must not be copy-assignable");
static_assert(!std::is_move_constructible_v<CustomerOperationQueryService>,
              "CustomerOperationQueryService must not be move-constructible");
static_assert(!std::is_move_assignable_v<CustomerOperationQueryService>,
              "CustomerOperationQueryService must not be move-assignable");
static_assert(
    std::is_constructible_v<CustomerOperationQueryService, const IDataRepository&, AuditLog&>,
    "CustomerOperationQueryService must accept const IDataRepository& and AuditLog&");

// Stub cục bộ hiện thực IDataRepository cho tra cứu chỉ đọc,
// cô lập khỏi lỗi biên dịch hiện tại ở src/domain/fees/Tariff.cpp khi link FakeDataRepository.
class LocalQueryRepo final : public IDataRepository {
public:
    void resetDebitNoteScanCount() noexcept { debitNoteScanCount_ = 0; }
    std::size_t debitNoteScanCount() const noexcept { return debitNoteScanCount_; }

    void beginTransaction() override { inTransaction_ = true; }
    void commit() override { inTransaction_ = false; }
    void rollback() override { inTransaction_ = false; }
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
    void saveContainer(const Container& c) override {
        containers_[c.getContainerId()] = std::make_unique<Container>(c);
    }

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
    void addDebitNote(std::unique_ptr<DebitNote> dn) override {
        const std::string id = dn->debitNoteId();
        debitNotes_.emplace(id, std::move(dn));
    }
    bool removeDraftDebitNote(const std::string& id) override {
        return debitNotes_.erase(id) > 0;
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

    bool inTransaction_ = false;
    mutable std::size_t debitNoteScanCount_ = 0;
    std::unordered_map<std::string, std::unique_ptr<Customer>> customers_;
    std::unordered_map<std::string, std::unique_ptr<Booking>> bookings_;
    std::unordered_map<std::string, std::unique_ptr<Shipment>> shipments_;
    std::unordered_map<std::string, std::unique_ptr<CustomerOperation>> operations_;
    std::unordered_map<std::string, std::unique_ptr<Container>> containers_;
    std::unordered_map<std::string, std::unique_ptr<DebitNote>> debitNotes_;
};

int g_failedChecks = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << '\n';
        ++g_failedChecks;
    }
}

template <typename ExceptionType, typename Fn>
void checkThrows(Fn&& fn, const char* message) {
    try {
        fn();
        std::cerr << "[FAIL] Expected exception not thrown: " << message << '\n';
        ++g_failedChecks;
    } catch (const ExceptionType&) {
        // Hợp lệ.
    } catch (...) {
        std::cerr << "[FAIL] Unexpected exception type: " << message << '\n';
        ++g_failedChecks;
    }
}

Booking makeBooking(const std::string& bookingId,
                    const std::string& customerId,
                    const DateTime& bookingDate,
                    const std::string& lineId = "LINE-01",
                    const std::string& routeId = "ROUTE-01") {
    return Booking(bookingId,
                   customerId,
                   lineId,
                   routeId,
                   bookingDate,
                   bookingDate.addDays(2),
                   {CargoItem("Electronics", Money(250000))});
}

Shipment makeShipment(const std::string& shipmentId,
                      const DateTime& createdAt,
                      const std::string& lineId = "LINE-01",
                      const std::string& routeId = "ROUTE-01") {
    return Shipment(shipmentId, lineId, routeId, createdAt);
}

std::unique_ptr<DebitNote> makeDraftDebitNote(const std::string& dnId,
                                              const std::string& shipmentId) {
    return std::make_unique<DebitNote>(
        dnId,
        shipmentId,
        DateTime(2026, 12, 18, 10, 0, 0),
        std::vector<DebitNoteFeeItem>{DebitNoteFeeItem("FREIGHT", "Ocean Freight", Money(800000))});
}

std::unique_ptr<DebitNote> makeIssuedDebitNote(const std::string& draftId,
                                               const std::string& issuedId,
                                               const std::string& shipmentId) {
    DebitNote draft(
        draftId,
        shipmentId,
        DateTime(2026, 12, 18, 10, 0, 0),
        std::vector<DebitNoteFeeItem>{DebitNoteFeeItem("FREIGHT", "Ocean Freight", Money(800000))});
    return std::make_unique<DebitNote>(
        draft.createIssuedSnapshot(issuedId, DateTime(2026, 12, 18, 12, 0, 0)));
}

void testUnauthorizedAndAuditLog() {
    LocalQueryRepo repo;
    repo.saveCustomer(Customer("CUST-001", "Nguyen Van A", "0912345678"));

    const IDataRepository& readOnlyRepo = repo;
    FakeClock clock(DateTime(2026, 12, 20, 11, 0, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    CustomerOperationQueryService service(readOnlyRepo, auditLog);

    const std::vector<std::string> invalidRoles = {"", "   ", "ADMIN", "nvdh", " NVDH ", "NVCT "};
    for (std::size_t i = 0; i < invalidRoles.size(); ++i) {
        const std::string corrId = "CORR-UNAUTH-" + std::to_string(i);
        CustomerOperationQueryResult res =
            service.queryByCustomerId(invalidRoles[i], "CUST-001", std::nullopt, corrId);
        check(res.getStatus() == CustomerOperationQueryStatus::Unauthorized,
              "invalid role returns Unauthorized");
        check(!res.getCustomerProfile().has_value(), "Unauthorized has no customerProfile");
        check(res.getOperations().empty(), "Unauthorized has empty operations");
        check(res.getMessage().has_value() && !res.getMessage()->empty(),
              "Unauthorized has non-empty reason");

        const AuditLogEntry entry = logger.readAll().back();
        check(!entry.succeeded(), "Unauthorized audit entry succeeded == false");
        check(entry.actionKind() == AuditActionKind::Reject, "Unauthorized audit action is Reject");
        check(entry.roleCode() == invalidRoles[i], "Unauthorized audit preserves rawRoleCode");
        check(entry.correlationId() == corrId, "Unauthorized audit records correlationId");
        check(entry.timestamp() == clock.now(), "Unauthorized audit uses IClock timestamp");
        check(entry.affectedObjects().size() == 1 &&
                  !entry.affectedObjects()[0].beforeValue().empty() &&
                  entry.affectedObjects()[0].beforeValue() ==
                      entry.affectedObjects()[0].afterValue(),
              "C-46: Unauthorized audit on existing customer records non-empty before == after snapshot");
    }

    // Khách hàng không tồn tại -> before == after rỗng theo C-46.
    CustomerOperationQueryResult unauthMissing =
        service.queryByCustomerId("GUEST", "CUST-404", std::nullopt, "CORR-UNAUTH-MISSING");
    check(unauthMissing.getStatus() == CustomerOperationQueryStatus::Unauthorized &&
              logger.readAll().back().affectedObjects().size() == 1 &&
              logger.readAll().back().affectedObjects()[0].beforeValue().empty() &&
              logger.readAll().back().affectedObjects()[0].afterValue().empty(),
          "C-46: Unauthorized audit on nonexistent customer records empty before/after");

    // Ưu tiên kiểm tra vai trò TRƯỚC kiểm tra bộ lọc (sai cả vai trò lẫn bộ lọc -> Unauthorized).
    CustomerOperationQueryResult roleFirst = service.queryByCustomerId(
        "INVALID_ROLE", "CUST-001", std::string_view("NotAStatus"), "CORR-ROLE-FIRST");
    check(roleFirst.getStatus() == CustomerOperationQueryStatus::Unauthorized,
          "role validation runs before filter validation");

    // Khi FakeAuditLogger lỗi vẫn từ chối an toàn không ném ngoại lệ.
    logger.setFailNextAppend(true);
    CustomerOperationQueryResult logFailRes =
        service.queryByCustomerId("GUEST", "   ", std::nullopt, "CORR-LOG-FAIL");
    check(logFailRes.getStatus() == CustomerOperationQueryStatus::Unauthorized,
          "Unauthorized still returned cleanly if AuditLogger fails");
}

void testInvalidFilterStatusAndAuditLog() {
    LocalQueryRepo repo;
    repo.saveCustomer(Customer("CUST-001", "Nguyen Van A", "0912345678"));
    const IDataRepository& readOnlyRepo = repo;
    FakeClock clock(DateTime(2026, 12, 20, 11, 10, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    CustomerOperationQueryService service(readOnlyRepo, auditLog);

    const auto outOfRange = static_cast<CustomerOperationStatus>(99);
    CustomerOperationQueryResult enumFailNvdh =
        service.queryByCustomerId("NVDH", "CUST-NONEXISTENT", outOfRange, "CORR-FILTER-1");
    check(enumFailNvdh.getStatus() == CustomerOperationQueryStatus::InvalidFilterStatus,
          "out-of-range enum filter returns InvalidFilterStatus before customer lookup");
    check(logger.entryCount() == 1 && logger.readAll().back().roleCode() == "NVDH" &&
              logger.readAll().back().actionKind() == AuditActionKind::Reject &&
              logger.readAll().back().affectedObjects()[0].beforeValue().empty(),
          "invalid enum filter logged to AuditLog with NVDH and empty snapshot for nonexistent customer");

    CustomerOperationQueryResult enumFailNvct =
        service.queryByCustomerId("NVCT", "CUST-NONEXISTENT", outOfRange, "CORR-FILTER-2");
    check(enumFailNvct.getStatus() == CustomerOperationQueryStatus::InvalidFilterStatus,
          "out-of-range enum filter rejected for NVCT");
    check(logger.readAll().back().roleCode() == "NVCT",
          "invalid enum filter logged to AuditLog with NVCT");

    // EC1-13: kiểm tra chuỗi bộ lọc sai trên KH tồn tại -> ghi snapshot before == after theo C-46.
    const std::vector<std::string> invalidFilters = {
        "", "   ", "BookingIssued", "InTransit", "inprogress", "Completed ", "Unknown"};
    for (std::size_t i = 0; i < invalidFilters.size(); ++i) {
        const std::string corrId = "CORR-STR-FILTER-" + std::to_string(i);
        CustomerOperationQueryResult res = service.queryByCustomerId(
            "NVDH", "CUST-001", std::string_view(invalidFilters[i]), corrId);
        check(res.getStatus() == CustomerOperationQueryStatus::InvalidFilterStatus,
              "invalid string filter returns InvalidFilterStatus (EC1-13)");
        check(!res.getCustomerProfile().has_value() && res.getOperations().empty(),
              "InvalidFilterStatus has no profile and empty operations");
        const AuditLogEntry entry = logger.readAll().back();
        check(entry.correlationId() == corrId &&
                  !entry.succeeded() &&
                  entry.affectedObjects().size() == 1 &&
                  !entry.affectedObjects()[0].beforeValue().empty() &&
                  entry.affectedObjects()[0].beforeValue() ==
                      entry.affectedObjects()[0].afterValue(),
              "C-46: invalid string filter logged to AuditLog with before == after snapshot");
    }

    checkThrows<std::invalid_argument>(
        [&] { (void)service.queryByCustomerId("NVDH", "CUST-001", std::nullopt, "   "); },
        "blank correlationId throws std::invalid_argument");
}

void testCustomerNotFoundVsEmptyOperations() {
    LocalQueryRepo repo;
    repo.saveCustomer(Customer("CUST-EMPTY", "Tran Thi Moi", "0901234567"));

    const IDataRepository& readOnlyRepo = repo;
    FakeClock clock(DateTime(2026, 12, 20, 11, 20, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    CustomerOperationQueryService service(readOnlyRepo, auditLog);

    // EC1-5: khách hàng không tồn tại / mã rỗng / mã có khoảng trắng -> CustomerNotFound.
    CustomerOperationQueryResult notFound1 = service.queryByCustomerId("NVDH", "CUST-999");
    check(notFound1.getStatus() == CustomerOperationQueryStatus::CustomerNotFound,
          "nonexistent customer returns CustomerNotFound (EC1-5)");
    check(!notFound1.getCustomerProfile().has_value(), "CustomerNotFound has no customerProfile");
    check(notFound1.getOperations().empty(), "CustomerNotFound has empty operations");

    CustomerOperationQueryResult notFoundBlank = service.queryByCustomerId("NVCT", "   ");
    check(notFoundBlank.getStatus() == CustomerOperationQueryStatus::CustomerNotFound,
          "blank customerId returns CustomerNotFound");

    CustomerOperationQueryResult notFoundSpace = service.queryByCustomerId("NVDH", "CUST 001");
    check(notFoundSpace.getStatus() == CustomerOperationQueryStatus::CustomerNotFound,
          "customerId with internal whitespace returns CustomerNotFound");

    // EC1-14: khách hàng tồn tại nhưng chưa có nghiệp vụ -> EmptyOperations KÈM customerProfile.
    CustomerOperationQueryResult emptyRes = service.queryByCustomerId("NVCT", "  CUST-EMPTY  ");
    check(emptyRes.getStatus() == CustomerOperationQueryStatus::EmptyOperations,
          "existing customer with 0 operations returns EmptyOperations (EC1-14)");
    check(emptyRes.getCustomerProfile().has_value() &&
              emptyRes.getCustomerProfile()->getCustomerId() == "CUST-EMPTY" &&
              emptyRes.getCustomerProfile()->getFullName() == "Tran Thi Moi",
          "EmptyOperations includes full customerProfile snapshot");
    check(emptyRes.getOperations().empty(), "EmptyOperations has empty operations");
    check(emptyRes.getMessage().has_value() && !emptyRes.getMessage()->empty(),
          "EmptyOperations has non-empty message");

    check(emptyRes != notFound1, "EmptyOperations distinct from CustomerNotFound");
    check(logger.entryCount() == 0, "valid queries do not write rejection AuditLog entries");
}

void testFoundLatestShipmentStatusContainerReleasedAndFiltering() {
    LocalQueryRepo repo;
    repo.saveCustomer(Customer("CUST-001", "Nguyen Van A", "0912345678"));
    repo.saveCustomer(Customer("CUST-OTHER", "Khach Hang Khac", "0988888888"));

    // 1. BK-001: InProgress, Shipment đang ArrivedAtPort.
    const DateTime d1(2026, 12, 10, 8, 0, 0);
    repo.saveBooking(makeBooking("BK-001", "CUST-001", d1));
    Shipment s1 = makeShipment("BK-001", d1);
    s1.assignContainer("CONT-001");
    s1.advanceStatus(ShipmentStatus::InTransit, d1.addDays(1));
    s1.advanceStatus(ShipmentStatus::ArrivedAtPort, d1.addDays(3));
    repo.saveShipment(s1);
    repo.saveCustomerOperation(CustomerOperation("CUST-001", "BK-001"));

    // 2. BK-002: Completed, Container đã thu hồi và tái phân bổ cho lô khác (EC1-12, EC1-17) + Issued DebitNote.
    const DateTime d2(2026, 12, 11, 8, 0, 0);
    repo.saveBooking(makeBooking("BK-002", "CUST-001", d2));
    Shipment s2 = makeShipment("BK-002", d2);
    Container sharedContainer("CONT-SHARED");
    sharedContainer.allocate("ROUTE-01", "BK-002");
    s2.assignContainer("CONT-SHARED");
    s2.advanceStatus(ShipmentStatus::InTransit, d2.addDays(1));
    s2.advanceStatus(ShipmentStatus::ArrivedAtPort, d2.addDays(2));
    s2.advanceStatus(ShipmentStatus::Completed, d2.addDays(3));
    s2.detachContainer();
    sharedContainer.release();
    sharedContainer.allocate("ROUTE-01", "BK-OTHER-CUST");
    repo.saveContainer(sharedContainer);
    repo.saveShipment(s2);
    repo.addDebitNote(makeIssuedDebitNote("DN-DRAFT-2", "DN-ISSUED-2", "BK-002"));
    CustomerOperation op2("CUST-001", "BK-002");
    op2.markCompleted("DN-ISSUED-2");
    repo.saveCustomerOperation(op2);

    // 3. BK-003: CancelledPendingDebitNote kèm Draft DebitNote (EC1-10) và Container đã thu hồi.
    const DateTime d3(2026, 12, 12, 8, 0, 0);
    Booking b3 = makeBooking("BK-003", "CUST-001", d3);
    b3.cancel();
    repo.saveBooking(b3);
    Shipment s3 = makeShipment("BK-003", d3);
    s3.assignContainer("CONT-003");
    s3.cancel(Money(150000), d3.addHours(4));
    s3.detachContainer();
    repo.saveShipment(s3);
    repo.addDebitNote(makeDraftDebitNote("DN-DRAFT-3", "BK-003"));
    CustomerOperation op3("CUST-001", "BK-003");
    op3.markCancelledPendingDebitNote();
    repo.saveCustomerOperation(op3);

    // 4. BK-004: Cancelled kèm Issued DebitNote.
    const DateTime d4(2026, 12, 13, 8, 0, 0);
    Booking b4 = makeBooking("BK-004", "CUST-001", d4);
    b4.cancel();
    repo.saveBooking(b4);
    Shipment s4 = makeShipment("BK-004", d4);
    s4.cancel(Money(150000), d4.addHours(2));
    repo.saveShipment(s4);
    repo.addDebitNote(makeIssuedDebitNote("DN-DRAFT-4", "DN-ISSUED-4", "BK-004"));
    CustomerOperation op4("CUST-001", "BK-004");
    op4.markCancelledPendingDebitNote();
    op4.markCancelled("DN-ISSUED-4");
    repo.saveCustomerOperation(op4);

    // Dữ liệu lỗi ở khách hàng khác không ảnh hưởng CUST-001.
    repo.saveCustomerOperation(CustomerOperation("CUST-OTHER", "BK-ORPHAN-OTHER"));

    const IDataRepository& readOnlyRepo = repo;
    FakeClock clock(DateTime(2026, 12, 20, 11, 30, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    CustomerOperationQueryService service(readOnlyRepo, auditLog);

    CustomerOperationQueryResult allNvdh = service.queryByCustomerId("NVDH", "CUST-001");
    check(allNvdh.getStatus() == CustomerOperationQueryStatus::Found, "NVDH query returns Found");
    check(allNvdh.getCustomerProfile().has_value() &&
              allNvdh.getCustomerProfile()->getCustomerId() == "CUST-001",
          "Found includes customerProfile");
    check(!allNvdh.getMessage().has_value(), "Found has empty message");
    check(allNvdh.getOperations().size() == 4, "Found returns all 4 operations of CUST-001");
    check(allNvdh.getOperations()[0].getBookingId() == "BK-001" &&
              allNvdh.getOperations()[0].getShipmentStatus() == ShipmentStatus::ArrivedAtPort &&
              allNvdh.getOperations()[0].getOperationStatus() == CustomerOperationStatus::InProgress,
          "BK-001 reflects latest ShipmentStatus ArrivedAtPort");
    check(allNvdh.getOperations()[1].getBookingId() == "BK-002" &&
              allNvdh.getOperations()[1].getShipmentStatus() == ShipmentStatus::Completed &&
              allNvdh.getOperations()[1].getOperationStatus() == CustomerOperationStatus::Completed &&
              allNvdh.getOperations()[1].getIssuedDebitNoteId() ==
                  std::optional<std::string>("DN-ISSUED-2"),
          "BK-002 succeeds after container released and reassigned (EC1-12, EC1-17)");
    check(allNvdh.getOperations()[2].getBookingId() == "BK-003" &&
              allNvdh.getOperations()[2].getOperationStatus() ==
                  CustomerOperationStatus::CancelledPendingDebitNote &&
              !allNvdh.getOperations()[2].getIssuedDebitNoteId().has_value(),
          "BK-003 permits Draft DebitNote while CancelledPendingDebitNote (EC1-10)");
    check(allNvdh.getOperations()[3].getBookingId() == "BK-004" &&
              allNvdh.getOperations()[3].getOperationStatus() == CustomerOperationStatus::Cancelled &&
              allNvdh.getOperations()[3].getIssuedDebitNoteId() ==
                  std::optional<std::string>("DN-ISSUED-4"),
          "BK-004 returns Cancelled with DN-ISSUED-4");

    CustomerOperationQueryResult allNvct = service.queryByCustomerId("NVCT", "CUST-001");
    check(allNvct == allNvdh, "NVCT receives identical query result as NVDH");

    // Cập nhật Shipment BK-001 sang Completed + thu hồi Container -> tra cứu lại phản ánh trạng thái mới nhất!
    s1.advanceStatus(ShipmentStatus::Completed, d1.addDays(4));
    s1.detachContainer();
    repo.saveShipment(s1);
    CustomerOperationQueryResult afterUpdate =
        service.queryByCustomerId("NVDH", "CUST-001", CustomerOperationStatus::InProgress);
    check(afterUpdate.getStatus() == CustomerOperationQueryStatus::Found &&
              afterUpdate.getOperations().size() == 1 &&
              afterUpdate.getOperations()[0].getBookingId() == "BK-001" &&
              afterUpdate.getOperations()[0].getShipmentStatus() == ShipmentStatus::Completed,
          "query always reads latest Shipment status without caching (EC1-12, EC1-17)");

    // Lọc bằng chuỗi hợp lệ (overload string_view).
    CustomerOperationQueryResult filteredByString =
        service.queryByCustomerId("NVCT", "CUST-001", std::string_view("CancelledPendingDebitNote"));
    check(filteredByString.getStatus() == CustomerOperationQueryStatus::Found &&
              filteredByString.getOperations().size() == 1 &&
              filteredByString.getOperations()[0].getBookingId() == "BK-003",
          "string filter overload filters accurately");

    // Lọc bằng trạng thái hợp lệ không khớp nghiệp vụ nào -> EmptyOperations kèm customerProfile.
    repo.saveCustomer(Customer("CUST-ONLY-INPROG", "Le Van C", "0911111111"));
    repo.saveBooking(makeBooking("BK-IP", "CUST-ONLY-INPROG", d1));
    repo.saveShipment(makeShipment("BK-IP", d1));
    repo.saveCustomerOperation(CustomerOperation("CUST-ONLY-INPROG", "BK-IP"));
    CustomerOperationQueryResult emptyByFilter =
        service.queryByCustomerId("NVDH", "CUST-ONLY-INPROG", CustomerOperationStatus::Completed);
    check(emptyByFilter.getStatus() == CustomerOperationQueryStatus::EmptyOperations &&
              emptyByFilter.getCustomerProfile().has_value() &&
              emptyByFilter.getCustomerProfile()->getCustomerId() == "CUST-ONLY-INPROG" &&
              emptyByFilter.getOperations().empty(),
          "no operations matching filter returns EmptyOperations with customerProfile");
    check(logger.entryCount() == 0, "successful queries do not append rejection audit entries");
}

void testDataInconsistencyScenariosEc15Ec16() {
    FakeClock clock(DateTime(2026, 12, 20, 11, 40, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    const DateTime d(2026, 12, 10, 8, 0, 0);

    // Case 1 (EC1-16): CustomerOperation đã lưu issuedDebitNoteId nhưng không tìm thấy DebitNote -> DataInconsistency & KHÔNG tự xóa mã!
    {
        LocalQueryRepo repo;
        repo.saveCustomer(Customer("CUST-001", "Nguyen Van A", "0912345678"));
        repo.saveBooking(makeBooking("BK-EC16", "CUST-001", d));
        Shipment s = makeShipment("BK-EC16", d);
        s.assignContainer("CONT-1");
        s.advanceStatus(ShipmentStatus::InTransit, d.addDays(1));
        s.advanceStatus(ShipmentStatus::ArrivedAtPort, d.addDays(2));
        s.advanceStatus(ShipmentStatus::Completed, d.addDays(3));
        s.detachContainer();
        repo.saveShipment(s);
        CustomerOperation op("CUST-001", "BK-EC16");
        op.markCompleted("DN-MISSING-404");
        repo.saveCustomerOperation(op);

        CustomerOperationQueryService service(repo, auditLog);
        const std::size_t logsBefore = logger.entryCount();
        CustomerOperationQueryResult res =
            service.queryByCustomerId("NVDH", "CUST-001", std::nullopt, "CORR-DI-1");
        check(res.getStatus() == CustomerOperationQueryStatus::DataInconsistency,
              "EC1-16 missing DebitNote returns DataInconsistency");
        check(!res.getCustomerProfile().has_value() && res.getOperations().empty(),
              "DataInconsistency has no profile and empty operations");
        check(repo.findCustomerOperationById("BK-EC16")->getIssuedDebitNoteId() ==
                  std::optional<std::string>("DN-MISSING-404"),
              "EC1-16 query does NOT erase issuedDebitNoteId from repository");
        check(logger.entryCount() == logsBefore + 1 &&
                  !logger.readAll().back().succeeded() &&
                  logger.readAll().back().correlationId() == "CORR-DI-1" &&
                  logger.readAll().back().affectedObjects().size() == 1 &&
                  !logger.readAll().back().affectedObjects()[0].beforeValue().empty() &&
                  logger.readAll().back().affectedObjects()[0].beforeValue() ==
                      logger.readAll().back().affectedObjects()[0].afterValue(),
              "Q3/C1-26: DataInconsistency records AuditLog failure with before == after snapshot");
    }

    // Case 2 (C1-16): CustomerOperation trỏ tới DebitNote đang là Draft -> DataInconsistency.
    {
        LocalQueryRepo repo;
        repo.saveCustomer(Customer("CUST-001", "Nguyen Van A", "0912345678"));
        Booking b = makeBooking("BK-DRAFT-REF", "CUST-001", d);
        b.cancel();
        repo.saveBooking(b);
        Shipment s = makeShipment("BK-DRAFT-REF", d);
        s.cancel(Money(100000), d.addHours(1));
        repo.saveShipment(s);
        repo.addDebitNote(makeDraftDebitNote("DN-DRAFT-ONLY", "BK-DRAFT-REF"));
        CustomerOperation op("CUST-001", "BK-DRAFT-REF");
        op.markCancelledPendingDebitNote();
        op.markCancelled("DN-DRAFT-ONLY");
        repo.saveCustomerOperation(op);

        CustomerOperationQueryService service(repo, auditLog);
        check(service.queryByCustomerId("NVCT", "CUST-001").getStatus() ==
                  CustomerOperationQueryStatus::DataInconsistency,
              "CustomerOperation referencing Draft DebitNote returns DataInconsistency");
    }

    // Case 3 (EC1-15): DebitNote đã phát hành nhưng thuộc shipmentId khác -> DataInconsistency.
    {
        LocalQueryRepo repo;
        repo.saveCustomer(Customer("CUST-001", "Nguyen Van A", "0912345678"));
        Booking b = makeBooking("BK-WRONG-DN", "CUST-001", d);
        b.cancel();
        repo.saveBooking(b);
        Shipment s = makeShipment("BK-WRONG-DN", d);
        s.cancel(Money(100000), d.addHours(1));
        repo.saveShipment(s);
        repo.addDebitNote(makeIssuedDebitNote("DN-D", "DN-WRONG-SHIP", "BK-DIFFERENT"));
        CustomerOperation op("CUST-001", "BK-WRONG-DN");
        op.markCancelledPendingDebitNote();
        op.markCancelled("DN-WRONG-SHIP");
        repo.saveCustomerOperation(op);

        CustomerOperationQueryService service(repo, auditLog);
        check(service.queryByCustomerId("NVDH", "CUST-001").getStatus() ==
                  CustomerOperationQueryStatus::DataInconsistency,
              "DebitNote belonging to different shipment returns DataInconsistency");
    }

    // Case 4 (EC1-15): Tồn tại Issued DebitNote cho Shipment nhưng CustomerOperation chưa có issuedDebitNoteId.
    {
        LocalQueryRepo repo;
        repo.saveCustomer(Customer("CUST-001", "Nguyen Van A", "0912345678"));
        repo.saveBooking(makeBooking("BK-UNSYNCED-DN", "CUST-001", d));
        Shipment s = makeShipment("BK-UNSYNCED-DN", d);
        s.assignContainer("CONT-1");
        s.advanceStatus(ShipmentStatus::InTransit, d.addDays(1));
        s.advanceStatus(ShipmentStatus::ArrivedAtPort, d.addDays(2));
        s.advanceStatus(ShipmentStatus::Completed, d.addDays(3));
        repo.saveShipment(s);
        repo.saveCustomerOperation(CustomerOperation("CUST-001", "BK-UNSYNCED-DN"));
        repo.addDebitNote(makeIssuedDebitNote("DN-D", "DN-ISSUED-UNSYNC", "BK-UNSYNCED-DN"));

        CustomerOperationQueryService service(repo, auditLog);
        check(service.queryByCustomerId("NVDH", "CUST-001").getStatus() ==
                  CustomerOperationQueryStatus::DataInconsistency,
              "Issued DebitNote without linked CustomerOperation returns DataInconsistency");
    }

    // Case 5 (EC1-15): Booking tồn tại cho khách hàng nhưng thiếu CustomerOperation.
    {
        LocalQueryRepo repo;
        repo.saveCustomer(Customer("CUST-001", "Nguyen Van A", "0912345678"));
        repo.saveBooking(makeBooking("BK-NO-OP", "CUST-001", d));
        repo.saveShipment(makeShipment("BK-NO-OP", d));

        CustomerOperationQueryService service(repo, auditLog);
        check(service.queryByCustomerId("NVDH", "CUST-001").getStatus() ==
                  CustomerOperationQueryStatus::DataInconsistency,
              "Booking without CustomerOperation returns DataInconsistency");
    }

    // Case 6 (EC1-15): CustomerOperation thiếu Booking tương ứng.
    {
        LocalQueryRepo repo;
        repo.saveCustomer(Customer("CUST-001", "Nguyen Van A", "0912345678"));
        repo.saveCustomerOperation(CustomerOperation("CUST-001", "BK-MISSING"));

        CustomerOperationQueryService service(repo, auditLog);
        check(service.queryByCustomerId("NVDH", "CUST-001").getStatus() ==
                  CustomerOperationQueryStatus::DataInconsistency,
              "CustomerOperation without Booking returns DataInconsistency");
    }

    // Case 7 (EC1-15): Thiếu Shipment hoặc lệch shippingLineId giữa Booking và Shipment.
    {
        LocalQueryRepo repo;
        repo.saveCustomer(Customer("CUST-001", "Nguyen Van A", "0912345678"));
        repo.saveBooking(makeBooking("BK-NO-SHIP", "CUST-001", d));
        repo.saveCustomerOperation(CustomerOperation("CUST-001", "BK-NO-SHIP"));

        CustomerOperationQueryService service(repo, auditLog);
        check(service.queryByCustomerId("NVDH", "CUST-001").getStatus() ==
                  CustomerOperationQueryStatus::DataInconsistency,
              "Booking without Shipment returns DataInconsistency");

        repo.saveShipment(makeShipment("BK-NO-SHIP", d, "LINE-DIFF", "ROUTE-01"));
        check(service.queryByCustomerId("NVDH", "CUST-001").getStatus() ==
                  CustomerOperationQueryStatus::DataInconsistency,
              "Shipment shippingLineId mismatch returns DataInconsistency");
    }

    // Case 8 (EC1-15): Lệch BookingStatus vs ShipmentStatus và lệch chéo CustomerOperationStatus vs ShipmentStatus.
    {
        LocalQueryRepo repo;
        repo.saveCustomer(Customer("CUST-001", "Nguyen Van A", "0912345678"));
        Booking b = makeBooking("BK-STATUS-MISMATCH", "CUST-001", d);
        b.cancel();
        repo.saveBooking(b);
        repo.saveShipment(makeShipment("BK-STATUS-MISMATCH", d));
        repo.saveCustomerOperation(CustomerOperation("CUST-001", "BK-STATUS-MISMATCH"));

        CustomerOperationQueryService service(repo, auditLog);
        check(service.queryByCustomerId("NVDH", "CUST-001").getStatus() ==
                  CustomerOperationQueryStatus::DataInconsistency,
              "Booking Cancelled vs Shipment BookingIssued returns DataInconsistency");

        Shipment s = *repo.findShipmentById("BK-STATUS-MISMATCH");
        s.cancel(Money(100000), d.addHours(1));
        repo.saveShipment(s);
        check(service.queryByCustomerId("NVDH", "CUST-001").getStatus() ==
                  CustomerOperationQueryStatus::DataInconsistency,
              "InProgress CustomerOperation vs Cancelled Shipment returns DataInconsistency");
    }

    // Tổng 10 nhánh kiểm tra DataInconsistency ở trên đều phải ghi nhận 10 bản ghi AuditLog (Q3, C1-26).
    check(logger.entryCount() == 10,
          "Q3/C1-26: all 10 DataInconsistency checks must append failure entries to AuditLog");
}

class ThrowingQueryAuditLogger final : public IAuditLogger {
public:
    bool append(const AuditLogEntry&) override {
        throw std::runtime_error("Simulated query audit logger failure");
    }
    std::vector<AuditLogEntry> readAll() const override { return {}; }
    std::vector<AuditLogEntry> findByCorrelationId(const std::string&) const override { return {}; }
    std::vector<AuditLogEntry> findByObjectId(const std::string&) const override { return {}; }
};

void testThrowingAuditLoggerAndOpt03QueryBehavior() {
    // 1. DRY-03/P2-NEW-03: recordFailure() ném ngoại lệ không được văng khỏi CustomerOperationQueryService.
    {
        LocalQueryRepo repo;
        repo.saveCustomer(Customer("CUST-001", "Nguyen Van A", "0912345678"));
        FakeClock clock(DateTime(2026, 12, 20, 12, 0, 0));
        ThrowingQueryAuditLogger logger;
        AuditLog auditLog(clock, logger);
        CustomerOperationQueryService service(repo, auditLog);

        const CustomerOperationQueryResult unauth =
            service.queryByCustomerId("GUEST", "CUST-001", std::nullopt, "CORR-Q-THROW-1");
        check(unauth.getStatus() == CustomerOperationQueryStatus::Unauthorized &&
                  unauth.getMessage().has_value() &&
                  unauth.getMessage()->find("audit logging failed - EC-17") != std::string::npos,
              "DRY-03/P2-NEW-03: Unauthorized catches throwing AuditLogger cleanly");

        const CustomerOperationQueryResult badFilterStr =
            service.queryByCustomerId("NVDH", "CUST-001", std::string_view("BadStatus"), "CORR-Q-THROW-2");
        check(badFilterStr.getStatus() == CustomerOperationQueryStatus::InvalidFilterStatus &&
                  badFilterStr.getMessage().has_value() &&
                  badFilterStr.getMessage()->find("audit logging failed - EC-17") != std::string::npos,
              "DRY-03/P2-NEW-03: InvalidFilterStatus (string) catches throwing AuditLogger cleanly");

        const CustomerOperationQueryResult badFilterEnum = service.queryByCustomerId(
            "NVCT", "CUST-001", static_cast<CustomerOperationStatus>(99), "CORR-Q-THROW-3");
        check(badFilterEnum.getStatus() == CustomerOperationQueryStatus::InvalidFilterStatus &&
                  badFilterEnum.getMessage().has_value() &&
                  badFilterEnum.getMessage()->find("audit logging failed - EC-17") != std::string::npos,
              "DRY-03/P2-NEW-03: InvalidFilterStatus (enum) catches throwing AuditLogger cleanly");

        // Q3: DataInconsistency khi AuditLogger ném ngoại lệ cũng phải bắt an toàn và gắn dấu hiệu EC-17.
        repo.saveCustomerOperation(CustomerOperation("CUST-001", "BK-ORPHAN-THROW"));
        const CustomerOperationQueryResult dataInconsistencyThrow =
            service.queryByCustomerId("NVDH", "CUST-001", std::nullopt, "CORR-Q-THROW-DI");
        check(dataInconsistencyThrow.getStatus() ==
                      CustomerOperationQueryStatus::DataInconsistency &&
                  dataInconsistencyThrow.getMessage().has_value() &&
                  dataInconsistencyThrow.getMessage()->find("audit logging failed - EC-17") !=
                      std::string::npos,
              "Q3/EC-17: DataInconsistency catches throwing AuditLogger cleanly");
    }

    // 2. OPT-03: Khách hàng chưa có nghiệp vụ thoát sớm không quét getAllDebitNotes();
    //    đồng thời lọc theo statusFilter vẫn phát hiện DataInconsistency trên nghiệp vụ không khớp bộ lọc.
    {
        LocalQueryRepo repo;
        const DateTime d(2026, 12, 10, 8, 0, 0);
        repo.saveCustomer(Customer("CUST-EMPTY", "Khach Rong", "0900000001"));
        repo.saveCustomer(Customer("CUST-MIXED", "Khach Co Loi", "0900000002"));
        repo.addDebitNote(makeIssuedDebitNote("DN-D-OTHER", "DN-I-OTHER", "BK-OTHER-999"));

        FakeClock clock(DateTime(2026, 12, 20, 12, 10, 0));
        FakeAuditLogger logger;
        AuditLog auditLog(clock, logger);
        CustomerOperationQueryService service(repo, auditLog);

        repo.resetDebitNoteScanCount();
        const CustomerOperationQueryResult emptyRes =
            service.queryByCustomerId("NVCT", "CUST-EMPTY");
        check(emptyRes.getStatus() == CustomerOperationQueryStatus::EmptyOperations &&
                  emptyRes.getCustomerProfile().has_value() &&
                  emptyRes.getCustomerProfile()->getCustomerId() == "CUST-EMPTY",
              "OPT-03: customer with 0 operations returns EmptyOperations with profile");
        check(repo.debitNoteScanCount() == 0,
              "OPT-03: customer with 0 operations skips scanning getAllDebitNotes()");

        // Thêm 1 nghiệp vụ InProgress bị thiếu Shipment cho CUST-MIXED; dù lọc theo Completed vẫn phải báo DataInconsistency.
        repo.saveBooking(makeBooking("BK-BROKEN-IP", "CUST-MIXED", d));
        repo.saveCustomerOperation(CustomerOperation("CUST-MIXED", "BK-BROKEN-IP"));
        const CustomerOperationQueryResult filteredInconsistent =
            service.queryByCustomerId("NVDH", "CUST-MIXED", CustomerOperationStatus::Completed);
        check(filteredInconsistent.getStatus() == CustomerOperationQueryStatus::DataInconsistency,
              "OPT-03: filtered query still detects DataInconsistency on non-matching operation");
    }
}

} // namespace

int main() {
    testUnauthorizedAndAuditLog();
    testInvalidFilterStatusAndAuditLog();
    testCustomerNotFoundVsEmptyOperations();
    testFoundLatestShipmentStatusContainerReleasedAndFiltering();
    testDataInconsistencyScenariosEc15Ec16();
    testThrowingAuditLoggerAndOpt03QueryBehavior();

    if (g_failedChecks != 0) {
        std::cerr << "CustomerOperationQueryServiceTest failed with " << g_failedChecks
                  << " error(s).\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
