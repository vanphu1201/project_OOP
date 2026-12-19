#include "domain/interfaces/IDataRepository.h"

#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using logistics::Booking;
using logistics::Container;
using logistics::Customer;
using logistics::CustomerOperation;
using logistics::DebitNote;
using logistics::IDataRepository;
using logistics::Shipment;
using logistics::ShippingLine;
using logistics::ShippingRoute;
using logistics::Tariff;
using logistics::TransactionScope;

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

// Stub Repository cục bộ chỉ phục vụ kiểm chứng cơ chế giao dịch RAII của TransactionScope.
class StubTransactionRepository final : public IDataRepository {
public:
    int beginCount = 0;
    int commitCount = 0;
    int rollbackCount = 0;
    bool inTransaction = false;
    bool throwOnCommit = false;

    void beginTransaction() override {
        ++beginCount;
        inTransaction = true;
    }

    void commit() override {
        if (throwOnCommit) {
            throw std::runtime_error("Simulated commit failure");
        }
        ++commitCount;
        inTransaction = false;
    }

    void rollback() override {
        ++rollbackCount;
        inTransaction = false;
    }

    bool isInTransaction() const noexcept override {
        return inTransaction;
    }

    // Stub tối thiểu cho các phương thức Entity (chưa dùng trong test TransactionScope).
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

    Shipment* findShipmentById(const std::string&) override { return nullptr; }
    const Shipment* findShipmentById(const std::string&) const override { return nullptr; }
    bool existsShipment(const std::string&) const override { return false; }
    std::vector<const Shipment*> getAllShipments() const override { return {}; }
    void saveShipment(const Shipment&) override {}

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
    std::vector<const Tariff*> getAllTariffs() const override { return {}; }
    void saveTariff(const Tariff&) override {}
};

// Nhóm 1: Commit bình thường
void testCommitSuccess() {
    StubTransactionRepository repo;
    {
        TransactionScope scope(repo);
        expectTrue(repo.isInTransaction(), "active inside scope");
        expectTrue(!scope.isCommitted(), "not yet committed");
        scope.commit();
        expectTrue(scope.isCommitted(), "committed flag true");
        expectTrue(!repo.isInTransaction(), "inactive after commit");
    }
    expectEqual(repo.beginCount, 1, "commit path beginCount == 1");
    expectEqual(repo.commitCount, 1, "commit path commitCount == 1");
    expectEqual(repo.rollbackCount, 0, "commit path rollbackCount == 0");
    std::cout << "[GROUP] TransactionScope commit valid: done\n";
}

// Nhóm 2: Thoát sớm không commit -> RAII tự động rollback
void testEarlyExitRollback() {
    StubTransactionRepository repo;
    {
        TransactionScope scope(repo);
        expectTrue(repo.isInTransaction(), "active before early exit");
        // Không gọi scope.commit()
    }
    expectEqual(repo.beginCount, 1, "early exit beginCount == 1");
    expectEqual(repo.commitCount, 0, "early exit commitCount == 0");
    expectEqual(repo.rollbackCount, 1, "early exit rollbackCount == 1");
    expectTrue(!repo.isInTransaction(), "inactive after auto rollback");
    std::cout << "[GROUP] TransactionScope early exit rollback: done\n";
}

// Nhóm 3: Ném ngoại lệ giữa giao dịch, commit lỗi, và gọi commit lần 2
void testExceptionsAndViolations() {
    // 3a. Ngoại lệ giữa scope -> destructor vẫn tự động rollback
    StubTransactionRepository repoEx;
    bool caught = false;
    try {
        TransactionScope scope(repoEx);
        throw std::runtime_error("Simulated domain failure");
    } catch (const std::runtime_error&) {
        caught = true;
    }
    expectTrue(caught, "runtime_error propagated");
    expectEqual(repoEx.beginCount, 1, "exception path beginCount == 1");
    expectEqual(repoEx.commitCount, 0, "exception path commitCount == 0");
    expectEqual(repoEx.rollbackCount, 1, "exception path rollbackCount == 1");

    // 3b. Gọi commit() lần hai -> ném std::logic_error, không double-commit
    StubTransactionRepository repoDouble;
    bool caughtDouble = false;
    {
        TransactionScope scope(repoDouble);
        scope.commit();
        try {
            scope.commit();
        } catch (const std::logic_error&) {
            caughtDouble = true;
        }
    }
    expectTrue(caughtDouble, "double commit throws logic_error");
    expectEqual(repoDouble.commitCount, 1, "no double commit executed");
    expectEqual(repoDouble.rollbackCount, 0, "no spurious rollback after committed");

    // 3c. repository.commit() ném lỗi -> committed_ vẫn false -> destructor rollback
    StubTransactionRepository repoCommitFail;
    repoCommitFail.throwOnCommit = true;
    bool caughtCommitFail = false;
    try {
        TransactionScope scope(repoCommitFail);
        scope.commit();
    } catch (const std::runtime_error&) {
        caughtCommitFail = true;
    }
    expectTrue(caughtCommitFail, "commit exception propagated");
    expectEqual(repoCommitFail.commitCount, 0, "commitCount stays 0 on failure");
    expectEqual(repoCommitFail.rollbackCount, 1, "destructor rolls back after commit failure");
    expectTrue(!repoCommitFail.isInTransaction(), "transaction closed after rollback");

    std::cout << "[GROUP] TransactionScope exceptions & violations: done\n";
}

} // namespace

int main() {
    std::cout << "=== Running TransactionScopeTest ===\n";
    testCommitSuccess();
    testEarlyExitRollback();
    testExceptionsAndViolations();
    std::cout << "=== SUMMARY: " << g_passed << " passed, " << g_failed << " failed ===\n";
    return g_failed == 0 ? 0 : 1;
}
