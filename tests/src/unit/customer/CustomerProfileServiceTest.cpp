#include "domain/customer/CustomerProfileService.h"

#include "domain/audit/AuditLog.h"
#include "domain/audit/AuditLogEntry.h"
#include "domain/common/DateTime.h"
#include "domain/customer/Customer.h"
#include "domain/interfaces/IAuditLogger.h"
#include "domain/interfaces/IDataRepository.h"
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
using logistics::Container;
using logistics::Customer;
using logistics::CustomerListResult;
using logistics::CustomerOperation;
using logistics::CustomerProfileResult;
using logistics::CustomerProfileService;
using logistics::CustomerProfileStatus;
using logistics::DateTime;
using logistics::DebitNote;
using logistics::FakeAuditLogger;
using logistics::FakeClock;
using logistics::IAuditLogger;
using logistics::IDataRepository;
using logistics::Shipment;
using logistics::ShippingLine;
using logistics::ShippingRoute;
using logistics::Tariff;

static_assert(!std::is_default_constructible_v<CustomerProfileService>,
              "CustomerProfileService must not be default-constructible");
static_assert(!std::is_copy_constructible_v<CustomerProfileService>,
              "CustomerProfileService must not be copy-constructible");
static_assert(!std::is_copy_assignable_v<CustomerProfileService>,
              "CustomerProfileService must not be copy-assignable");
static_assert(!std::is_move_constructible_v<CustomerProfileService>,
              "CustomerProfileService must not be move-constructible");
static_assert(!std::is_move_assignable_v<CustomerProfileService>,
              "CustomerProfileService must not be move-assignable");
static_assert(std::is_constructible_v<CustomerProfileService, IDataRepository&, AuditLog&>,
              "CustomerProfileService must accept IDataRepository& and AuditLog&");

// Stub cục bộ hiện thực IDataRepository (hỗ trợ TransactionScope + setFailOnCommit),
// giúp cô lập khỏi lỗi biên dịch hiện tại của src/domain/fees/Tariff.cpp khi link FakeDataRepository.
class LocalCustomerRepo final : public IDataRepository {
public:
    void setFailOnCommit(bool shouldFail) noexcept { failOnCommit_ = shouldFail; }

    void beginTransaction() override {
        if (inTransaction_) {
            throw std::logic_error("Transaction already active");
        }
        snapshot_.clear();
        for (const auto& [id, ptr] : customers_) {
            snapshot_.emplace(id, *ptr);
        }
        inTransaction_ = true;
    }

    void commit() override {
        if (!inTransaction_) {
            throw std::logic_error("No active transaction");
        }
        if (failOnCommit_) {
            throw std::runtime_error("Simulated commit failure");
        }
        snapshot_.clear();
        inTransaction_ = false;
    }

    void rollback() override {
        if (!inTransaction_) {
            throw std::logic_error("No active transaction");
        }
        customers_.clear();
        for (const auto& [id, val] : snapshot_) {
            customers_.emplace(id, std::make_unique<Customer>(val));
        }
        snapshot_.clear();
        inTransaction_ = false;
    }

    bool isInTransaction() const noexcept override { return inTransaction_; }

    Customer* findCustomerById(const std::string& id) override {
        const auto it = customers_.find(id);
        return it != customers_.end() ? it->second.get() : nullptr;
    }
    const Customer* findCustomerById(const std::string& id) const override {
        const auto it = customers_.find(id);
        return it != customers_.end() ? it->second.get() : nullptr;
    }
    bool existsCustomer(const std::string& id) const override {
        return customers_.find(id) != customers_.end();
    }
    std::vector<const Customer*> getAllCustomers() const override {
        std::vector<const Customer*> result;
        result.reserve(customers_.size());
        for (const auto& [id, ptr] : customers_) {
            (void)id;
            result.push_back(ptr.get());
        }
        return result;
    }
    void saveCustomer(const Customer& customer) override {
        customers_[customer.getCustomerId()] = std::make_unique<Customer>(customer);
    }

    Booking* findBookingById(const std::string&) override { return nullptr; }
    const Booking* findBookingById(const std::string&) const override { return nullptr; }
    bool existsBooking(const std::string&) const override { return false; }
    std::vector<const Booking*> getAllBookings() const override { return {}; }
    void saveBooking(const Booking&) override {}

    Shipment* findShipmentById(const std::string&) override { return nullptr; }
    const Shipment* findShipmentById(const std::string&) const override { return nullptr; }
    bool existsShipment(const std::string&) const override { return false; }
    std::vector<const Shipment*> getAllShipments() const override { return {}; }
    void saveShipment(const Shipment&) override {}

    CustomerOperation* findCustomerOperationById(const std::string&) override { return nullptr; }
    const CustomerOperation* findCustomerOperationById(const std::string&) const override {
        return nullptr;
    }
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
    std::vector<const Tariff*> getAllTariffs() const override { return {}; }
    void saveTariff(const Tariff&) override {}

private:
    bool inTransaction_ = false;
    bool failOnCommit_ = false;
    std::unordered_map<std::string, std::unique_ptr<Customer>> customers_;
    std::unordered_map<std::string, Customer> snapshot_;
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

void testCreateAndFindCustomerSuccess() {
    LocalCustomerRepo repo;
    FakeClock clock(DateTime(2026, 12, 20, 9, 0, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    CustomerProfileService service(repo, auditLog);

    CustomerProfileResult created = service.createCustomer(
        "NVDH", "  CUST-001  ", "  Nguyen Van A  ", "0912345678", "CORR-CREATE-1");

    check(created.succeeded(), "NVDH createCustomer succeeds");
    check(created.status() == CustomerProfileStatus::Succeeded, "create status Succeeded");
    check(created.auditLogged(), "create auditLogged true");
    check(created.customer().has_value(), "create returns customer snapshot");
    check(created.customer()->getCustomerId() == "CUST-001", "customerId trimmed");
    check(created.customer()->getFullName() == "Nguyen Van A", "fullName trimmed");
    check(created.customer()->getPhoneNumber() == "0912345678", "phoneNumber preserved");

    check(logger.entryCount() == 1, "create appends 1 audit entry");
    const AuditLogEntry entry = logger.readAll().back();
    check(entry.succeeded(), "audit entry succeeded");
    check(entry.roleCode() == "NVDH", "audit role NVDH");
    check(entry.actionKind() == AuditActionKind::Create, "audit action Create");
    check(entry.correlationId() == "CORR-CREATE-1", "audit correlationId matches");
    check(entry.affectedObjects().size() == 1 &&
              entry.affectedObjects()[0].beforeValue().empty() &&
              !entry.affectedObjects()[0].afterValue().empty(),
          "create audit has empty before and non-empty after");

    // Cả NVDH và NVCT đều tra cứu được hồ sơ khách hàng (C1-25).
    CustomerProfileResult foundByNvdh = service.findCustomer("NVDH", " CUST-001 ");
    check(foundByNvdh.succeeded() && foundByNvdh.customer().has_value() &&
              foundByNvdh.customer()->getFullName() == "Nguyen Van A",
          "NVDH can find customer");

    CustomerProfileResult foundByNvct = service.findCustomer("NVCT", "CUST-001");
    check(foundByNvct.succeeded() && foundByNvct.customer().has_value() &&
              foundByNvct.customer()->getPhoneNumber() == "0912345678",
          "NVCT can find customer");

    // Tra cứu bình thường không ghi thêm AuditLog.
    check(logger.entryCount() == 1, "normal findCustomer does not append audit entry");

    // listCustomers trả danh sách sắp xếp theo customerId.
    (void)service.createCustomer("NVDH", "CUST-000", "Tran Thi B", "0987654321", "CORR-CREATE-2");
    CustomerListResult listRes = service.listCustomers("NVCT");
    check(listRes.succeeded() && listRes.customers().size() == 2, "NVCT can list customers");
    check(listRes.customers()[0].getCustomerId() == "CUST-000" &&
              listRes.customers()[1].getCustomerId() == "CUST-001",
          "listCustomers sorted ascending by customerId");
}

void testAuthorizationAndAuditLog() {
    LocalCustomerRepo repo;
    FakeClock clock(DateTime(2026, 12, 20, 9, 10, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    CustomerProfileService service(repo, auditLog);

    (void)service.createCustomer("NVDH", "CUST-001", "Nguyen Van A", "0912345678", "CORR-INIT");

    // NVCT không được tạo khách hàng (C1-25, EC1-19).
    CustomerProfileResult nvctCreate = service.createCustomer(
        "NVCT", "CUST-002", "Le Van C", "0900000001", "CORR-UNAUTH-1");
    check(!nvctCreate.succeeded() && nvctCreate.status() == CustomerProfileStatus::Unauthorized,
          "NVCT rejected from createCustomer");
    check(!repo.existsCustomer("CUST-002"), "unauthorized create leaves repo unchanged");

    // Vai trò sai/rỗng bị chặn và giữ nguyên rawRoleCode trong AuditLog.
    CustomerProfileResult emptyRoleCreate = service.createCustomer(
        "", "CUST-002", "Le Van C", "0900000001", "CORR-UNAUTH-2");
    check(emptyRoleCreate.status() == CustomerProfileStatus::Unauthorized,
          "empty role rejected from createCustomer");
    const AuditLogEntry emptyRoleEntry = logger.readAll().back();
    check(!emptyRoleEntry.succeeded() && emptyRoleEntry.roleCode().empty() &&
              emptyRoleEntry.actionKind() == AuditActionKind::Reject,
          "empty rawRoleCode preserved in AuditLog");

    // NVCT không được cập nhật hồ sơ khách hàng (C-46: lưu snapshot before == after của KH đang tồn tại).
    CustomerProfileResult nvctUpdate = service.updateCustomer(
        "NVCT", "CUST-001", std::string("New Name"), std::nullopt, "CORR-UNAUTH-3");
    check(nvctUpdate.status() == CustomerProfileStatus::Unauthorized,
          "NVCT rejected from updateCustomer");
    check(repo.findCustomerById("CUST-001")->getFullName() == "Nguyen Van A",
          "unauthorized update leaves customer unchanged");
    const AuditLogEntry nvctUpdEntry = logger.readAll().back();
    check(!nvctUpdEntry.succeeded() &&
              nvctUpdEntry.affectedObjects().size() == 1 &&
              !nvctUpdEntry.affectedObjects()[0].beforeValue().empty() &&
              nvctUpdEntry.affectedObjects()[0].beforeValue() ==
                  nvctUpdEntry.affectedObjects()[0].afterValue(),
          "C-46: unauthorized update on existing customer records before == after snapshot");

    // Vai trò sai bị chặn khi findCustomer và listCustomers.
    CustomerProfileResult badFind = service.findCustomer("ADMIN", "CUST-001", "CORR-UNAUTH-4");
    check(badFind.status() == CustomerProfileStatus::Unauthorized,
          "invalid role rejected from findCustomer");
    check(logger.readAll().back().roleCode() == "ADMIN",
          "findCustomer rejection preserves rawRoleCode");

    CustomerListResult badList = service.listCustomers("nvdh", "CORR-UNAUTH-5");
    check(!badList.succeeded() && badList.status() == CustomerProfileStatus::Unauthorized,
          "wrong-case role rejected from listCustomers");
    check(logger.readAll().back().roleCode() == "nvdh",
          "listCustomers rejection preserves rawRoleCode");
}

void testValidationDuplicateAndAtomicUpdate() {
    LocalCustomerRepo repo;
    FakeClock clock(DateTime(2026, 12, 20, 9, 20, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    CustomerProfileService service(repo, auditLog);

    // Tái sử dụng luật phoneNumber 10 chữ số, KHÔNG trim (C1-4).
    CustomerProfileResult paddedPhone = service.createCustomer(
        "NVDH", "CUST-001", "Nguyen Van A", " 0912345678 ", "CORR-VAL-1");
    check(paddedPhone.status() == CustomerProfileStatus::InvalidInput,
          "phoneNumber with leading/trailing spaces rejected without trimming");
    check(!repo.existsCustomer("CUST-001"), "invalid create does not save");

    CustomerProfileResult badId = service.createCustomer(
        "NVDH", "CUST 001", "Nguyen Van A", "0912345678", "CORR-VAL-2");
    check(badId.status() == CustomerProfileStatus::InvalidInput,
          "customerId with internal whitespace rejected");

    // EC1-2 / EC1-19: tạo hồ sơ với mã rỗng hoặc họ tên chỉ khoảng trắng -> InvalidInput + AuditLog.
    CustomerProfileResult emptyId = service.createCustomer(
        "NVDH", "", "Nguyen Van A", "0912345678", "CORR-VAL-EMPTY-ID");
    check(emptyId.status() == CustomerProfileStatus::InvalidInput && emptyId.auditLogged(),
          "EC1-2: empty customerId rejected with AuditLog");
    CustomerProfileResult blankName = service.createCustomer(
        "NVDH", "CUST-BLANK", "   ", "0912345678", "CORR-VAL-BLANK-NAME");
    check(blankName.status() == CustomerProfileStatus::InvalidInput && blankName.auditLogged(),
          "EC1-2: whitespace-only fullName on create rejected with AuditLog");
    check(!repo.existsCustomer("CUST-BLANK"), "invalid blank-name create leaves repo unchanged");

    // Tạo hợp lệ rồi thử tạo trùng customerId (EC1-1).
    CustomerProfileResult ok = service.createCustomer(
        "NVDH", "CUST-001", "Nguyen Van A", "0912345678", "CORR-VAL-3");
    check(ok.succeeded(), "initial create succeeds");

    CustomerProfileResult dup = service.createCustomer(
        "NVDH", "  CUST-001 ", "Another Name", "0999999999", "CORR-VAL-4");
    check(dup.status() == CustomerProfileStatus::DuplicateCustomerId,
          "duplicate customerId rejected (EC1-1)");
    check(repo.findCustomerById("CUST-001")->getFullName() == "Nguyen Van A",
          "duplicate create preserves original customer");

    // updateCustomer không truyền trường nào (EC1-2) -> InvalidInput, giữ nguyên dữ liệu cũ.
    CustomerProfileResult noField = service.updateCustomer(
        "NVDH", "CUST-001", std::nullopt, std::nullopt, "CORR-UPD-1");
    check(noField.status() == CustomerProfileStatus::InvalidInput,
          "updateCustomer with no fields rejected");

    // EC1-2 / EC1-19: updateCustomer với họ tên chỉ khoảng trắng -> InvalidInput + AuditLog (before == after).
    CustomerProfileResult blankUpdName = service.updateCustomer(
        "NVDH", "CUST-001", std::string("   "), std::nullopt, "CORR-UPD-BLANK-NAME");
    check(blankUpdName.status() == CustomerProfileStatus::InvalidInput &&
              blankUpdName.auditLogged(),
          "EC1-2: whitespace-only fullName on update rejected with AuditLog");
    check(repo.findCustomerById("CUST-001")->getFullName() == "Nguyen Van A",
          "EC1-2: whitespace-only update preserves old fullName");
    const AuditLogEntry blankUpdEntry = logger.readAll().back();
    check(!blankUpdEntry.succeeded() &&
              blankUpdEntry.affectedObjects().size() == 1 &&
              !blankUpdEntry.affectedObjects()[0].beforeValue().empty() &&
              blankUpdEntry.affectedObjects()[0].beforeValue() ==
                  blankUpdEntry.affectedObjects()[0].afterValue(),
          "C-46: failed update records before == after snapshot");

    // EC1-4 (Q2): chủ động từ chối yêu cầu đổi customerId + ghi AuditLog (before == after).
    CustomerProfileResult renameAttempt = service.updateCustomer(
        "NVDH",
        "CUST-001",
        std::string("Ten Moi"),
        std::string("0988776655"),
        "CORR-EC1-4-RENAME",
        std::string("CUST-999"));
    check(!renameAttempt.succeeded() &&
              renameAttempt.status() == CustomerProfileStatus::InvalidInput &&
              renameAttempt.auditLogged(),
          "EC1-4: requestedNewCustomerId differing from customerId must be rejected");
    check(repo.findCustomerById("CUST-001")->getFullName() == "Nguyen Van A" &&
              repo.findCustomerById("CUST-001")->getPhoneNumber() == "0912345678" &&
              !repo.existsCustomer("CUST-999"),
          "EC1-4: rejected rename preserves old customer and does not create new ID");
    const AuditLogEntry ec14Entry = logger.readAll().back();
    check(!ec14Entry.succeeded() &&
              ec14Entry.correlationId() == "CORR-EC1-4-RENAME" &&
              ec14Entry.affectedObjects().size() == 1 &&
              !ec14Entry.affectedObjects()[0].beforeValue().empty() &&
              ec14Entry.affectedObjects()[0].beforeValue() ==
                  ec14Entry.affectedObjects()[0].afterValue(),
          "EC1-4/C-46: rejected rename records AuditLog with before == after");

    CustomerProfileResult renameBlank = service.updateCustomer(
        "NVDH", "CUST-001", std::string("Ten Moi"), std::nullopt, "CORR-EC1-4-BLANK", std::string("   "));
    check(renameBlank.status() == CustomerProfileStatus::InvalidInput && renameBlank.auditLogged(),
          "EC1-4: blank requestedNewCustomerId rejected");

    // Truyền requestedNewCustomerId trùng đúng customerId hiện tại (sau trim) -> hợp lệ bình thường.
    CustomerProfileResult sameIdUpdate = service.updateCustomer(
        "NVDH", "CUST-001", std::string("Nguyen Van A"), std::nullopt, "CORR-EC1-4-SAME", std::string("  CUST-001  "));
    check(sameIdUpdate.succeeded(),
          "EC1-4: requestedNewCustomerId matching current customerId is allowed");

    // updateCustomer nguyên tử: tên hợp lệ + SĐT sai -> từ chối cả thao tác (EC1-3, EC1-19).
    CustomerProfileResult partialBad = service.updateCustomer(
        "NVDH", "CUST-001", std::string("Nguyen Van B"), std::string("09123"), "CORR-UPD-2");
    check(partialBad.status() == CustomerProfileStatus::InvalidInput,
          "updateCustomer with invalid phone rejected atomically");
    check(repo.findCustomerById("CUST-001")->getFullName() == "Nguyen Van A" &&
              repo.findCustomerById("CUST-001")->getPhoneNumber() == "0912345678",
          "atomic update preserves old fullName and phoneNumber");

    // updateCustomer khách không tồn tại -> CustomerNotFound.
    CustomerProfileResult missingUpd = service.updateCustomer(
        "NVDH", "CUST-999", std::string("New Name"), std::nullopt, "CORR-UPD-3");
    check(missingUpd.status() == CustomerProfileStatus::CustomerNotFound,
          "updateCustomer on nonexistent customer returns CustomerNotFound");

    // updateCustomer hợp lệ -> cập nhật thành công và ghi AuditLog before -> after.
    CustomerProfileResult okUpd = service.updateCustomer(
        "NVDH", "CUST-001", std::string("  Nguyen Van B  "), std::string("0988776655"), "CORR-UPD-4");
    check(okUpd.succeeded() && okUpd.auditLogged(), "valid updateCustomer succeeds");
    check(okUpd.customer()->getFullName() == "Nguyen Van B" &&
              okUpd.customer()->getPhoneNumber() == "0988776655",
          "updated customer snapshot matches");
    const AuditLogEntry updEntry = logger.readAll().back();
    check(updEntry.succeeded() && updEntry.actionKind() == AuditActionKind::Update,
          "update audit entry recorded as Update");
    check(updEntry.affectedObjects()[0].beforeValue() != updEntry.affectedObjects()[0].afterValue(),
          "update audit entry captures before and after values");

    // findCustomer không tồn tại hoặc mã rỗng -> CustomerNotFound.
    check(service.findCustomer("NVDH", "CUST-404").status() == CustomerProfileStatus::CustomerNotFound,
          "findCustomer missing returns CustomerNotFound");
    check(service.findCustomer("NVCT", "   ").status() == CustomerProfileStatus::CustomerNotFound,
          "findCustomer blank returns CustomerNotFound");

    // correlationId rỗng ném std::invalid_argument.
    checkThrows<std::invalid_argument>(
        [&] { (void)service.findCustomer("NVDH", "CUST-001", "   "); },
        "blank correlationId throws std::invalid_argument");
}

void testTransactionRollbackAndAuditFailureEc17() {
    LocalCustomerRepo repo;
    FakeClock clock(DateTime(2026, 12, 20, 9, 30, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    CustomerProfileService service(repo, auditLog);

    // Giả lập lỗi commit khi tạo -> TransactionScope tự rollback, không còn trong repo.
    repo.setFailOnCommit(true);
    CustomerProfileResult commitFail = service.createCustomer(
        "NVDH", "CUST-FAIL", "Nguyen Fail", "0912345678", "CORR-COMMIT-FAIL");
    check(!commitFail.succeeded() && commitFail.status() == CustomerProfileStatus::PersistenceFailed,
          "commit failure returns PersistenceFailed");
    check(!repo.existsCustomer("CUST-FAIL"), "rollback removes uncommitted customer");
    check(!repo.isInTransaction(), "transaction closed after rollback");
    check(logger.entryCount() == 1 && !logger.readAll().back().succeeded(),
          "commit failure recorded in AuditLog");

    // Giả lập lỗi ghi AuditLog sau khi lưu (EC-17) -> không báo thành công!
    repo.setFailOnCommit(false);
    logger.setFailNextAppend(true);
    CustomerProfileResult auditFail = service.createCustomer(
        "NVDH", "CUST-EC17", "Nguyen Audit", "0912345678", "CORR-AUDIT-FAIL");
    check(!auditFail.succeeded() && auditFail.status() == CustomerProfileStatus::AuditLogFailed,
          "audit log failure returns AuditLogFailed (EC-17)");
    check(!auditFail.auditLogged(), "auditLogged is false on EC-17");

    // Giả lập lỗi commit khi update -> rollback giữ nguyên giá trị cũ.
    repo.setFailOnCommit(true);
    CustomerProfileResult updCommitFail = service.updateCustomer(
        "NVDH", "CUST-EC17", std::string("Changed Name"), std::nullopt, "CORR-UPD-COMMIT-FAIL");
    check(!updCommitFail.succeeded() &&
              updCommitFail.status() == CustomerProfileStatus::PersistenceFailed,
          "update commit failure returns PersistenceFailed");
    check(repo.findCustomerById("CUST-EC17")->getFullName() == "Nguyen Audit",
          "update rollback preserves previous customer name");

    // Giả lập lỗi ghi AuditLog khi update (EC-17).
    repo.setFailOnCommit(false);
    logger.setFailNextAppend(true);
    CustomerProfileResult updAuditFail = service.updateCustomer(
        "NVDH", "CUST-EC17", std::string("Changed Name"), std::nullopt, "CORR-UPD-AUDIT-FAIL");
    check(!updAuditFail.succeeded() &&
              updAuditFail.status() == CustomerProfileStatus::AuditLogFailed,
          "update audit log failure returns AuditLogFailed (EC-17)");
}

// Stub IAuditLogger hỗ trợ ném std::runtime_error để kiểm thử bảo vệ ngoại lệ hậu commit (P1-14).
class ThrowingProfileAuditLogger final : public IAuditLogger {
public:
    void setThrowOnNextAppend(bool shouldThrow) noexcept { throwOnNextAppend_ = shouldThrow; }

    bool append(const AuditLogEntry& entry) override {
        if (throwOnNextAppend_) {
            throwOnNextAppend_ = false;
            throw std::runtime_error("Simulated audit logger exception");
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

void testPostCommitAuditExceptionHandling() {
    LocalCustomerRepo repo;
    FakeClock clock(DateTime(2026, 12, 20, 9, 45, 0));
    ThrowingProfileAuditLogger logger;
    AuditLog auditLog(clock, logger);
    CustomerProfileService service(repo, auditLog);

    // createCustomer: append() ném std::runtime_error sau commit() -> trả AuditLogFailed, dữ liệu vẫn đã commit.
    logger.setThrowOnNextAppend(true);
    CustomerProfileResult createRes = service.createCustomer(
        "NVDH", "CUST-EX1", "Nguyen Post Commit", "0912345678", "CORR-EX-CREATE");
    check(!createRes.succeeded() &&
              createRes.status() == CustomerProfileStatus::AuditLogFailed &&
              !createRes.auditLogged(),
          "P1-14: createCustomer catches post-commit audit exception and returns AuditLogFailed");
    check(repo.existsCustomer("CUST-EX1") &&
              repo.findCustomerById("CUST-EX1")->getFullName() == "Nguyen Post Commit",
          "P1-14: createCustomer data remains committed in repository");

    // updateCustomer: append() ném std::runtime_error sau commit() -> trả AuditLogFailed, dữ liệu mới vẫn đã commit.
    logger.setThrowOnNextAppend(true);
    CustomerProfileResult updateRes = service.updateCustomer(
        "NVDH", "CUST-EX1", std::string("Nguyen Updated"), std::string("0987654321"), "CORR-EX-UPDATE");
    check(!updateRes.succeeded() &&
              updateRes.status() == CustomerProfileStatus::AuditLogFailed &&
              !updateRes.auditLogged(),
          "P1-14: updateCustomer catches post-commit audit exception and returns AuditLogFailed");
    check(repo.findCustomerById("CUST-EX1")->getFullName() == "Nguyen Updated" &&
              repo.findCustomerById("CUST-EX1")->getPhoneNumber() == "0987654321",
          "P1-14: updateCustomer data remains committed in repository");
}

} // namespace

int main() {
    testCreateAndFindCustomerSuccess();
    testAuthorizationAndAuditLog();
    testValidationDuplicateAndAtomicUpdate();
    testTransactionRollbackAndAuditFailureEc17();
    testPostCommitAuditExceptionHandling();

    if (g_failedChecks != 0) {
        std::cerr << "CustomerProfileServiceTest failed with " << g_failedChecks
                  << " error(s).\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
