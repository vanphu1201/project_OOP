#include "domain/audit/AuditLog.h"
#include "domain/undo/UndoService.h"
#include "fakes/FakeAuditLogger.h"
#include "fakes/FakeClock.h"

#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using logistics::AffectedObjectChange;
using logistics::AuditLog;
using logistics::Booking;
using logistics::Container;
using logistics::Customer;
using logistics::CustomerOperation;
using logistics::DateTime;
using logistics::DebitNote;
using logistics::FakeAuditLogger;
using logistics::FakeClock;
using logistics::IDataRepository;
using logistics::IUndoableCommand;
using logistics::Role;
using logistics::Shipment;
using logistics::ShippingLine;
using logistics::ShippingRoute;
using logistics::Tariff;
using logistics::UndoResult;
using logistics::UndoService;
using logistics::UndoableOperationType;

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

// Stub Repository để đếm số lần begin/commit/rollback và giả lập lỗi commit.
class StubRepo final : public IDataRepository {
public:
    int beginCount = 0;
    int commitCount = 0;
    int rollbackCount = 0;
    bool inTransaction = false;
    bool throwOnCommit = false;

    void beginTransaction() override { ++beginCount; inTransaction = true; }
    void commit() override {
        if (throwOnCommit) {
            throw std::runtime_error("Simulated commit failure");
        }
        ++commitCount;
        inTransaction = false;
    }
    void rollback() override { ++rollbackCount; inTransaction = false; }
    bool isInTransaction() const noexcept override { return inTransaction; }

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

enum class StubMode { Succeed, ReturnFailure, ThrowException };

class StubCommand final : public IUndoableCommand {
public:
    StubCommand(Role role,
                UndoableOperationType opType,
                std::string label,
                std::vector<std::string>& executionLog,
                StubMode mode = StubMode::Succeed)
        : role_(role),
          opType_(opType),
          label_(std::move(label)),
          executionLog_(executionLog),
          mode_(mode) {}

    Role allowedRole() const noexcept override { return role_; }
    UndoableOperationType operationType() const noexcept override { return opType_; }
    std::string description() const override { return label_; }

    UndoResult undo() override {
        executionLog_.push_back(label_);
        if (mode_ == StubMode::ThrowException) {
            throw std::runtime_error("Simulated command exception");
        }
        if (mode_ == StubMode::ReturnFailure) {
            return UndoResult::failure(
                "UNDO_" + label_,
                {AffectedObjectChange("Entity", label_, "OLD", "OLD")},
                "Business precondition violated"
            );
        }
        const std::string afterVal = (opType_ == UndoableOperationType::CreateDraftDebitNote) ? "" : "NEW";
        return UndoResult::success(
            "UNDO_" + label_,
            {AffectedObjectChange("Entity", label_, "OLD", afterVal)}
        );
    }

private:
    Role role_;
    UndoableOperationType opType_;
    std::string label_;
    std::vector<std::string>& executionLog_;
    StubMode mode_;
};

// Nhóm 1: Hai stack độc lập NVDH & NVCT, LIFO đúng thứ tự và ghi AuditLog
void testIndependentStacksAndLifo() {
    StubRepo repo;
    FakeClock clock(DateTime(2026, 12, 20, 0, 10, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    UndoService service(repo, auditLog);
    std::vector<std::string> execLog;

    service.reserveCapacity(Role::NVDH);
    service.registerCommand(Role::NVDH, std::make_unique<StubCommand>(
        Role::NVDH, UndoableOperationType::RecordSurcharge, "DH-1", execLog));
    service.reserveCapacity(Role::NVDH);
    service.registerCommand(Role::NVDH, std::make_unique<StubCommand>(
        Role::NVDH, UndoableOperationType::AllocateContainer, "DH-2", execLog));
    service.reserveCapacity(Role::NVCT);
    service.registerCommand(Role::NVCT, std::make_unique<StubCommand>(
        Role::NVCT, UndoableOperationType::CreateDraftDebitNote, "CT-1", execLog));

    expectEqual(service.pendingCount(Role::NVDH), std::size_t{2}, "NVDH pending == 2");
    expectEqual(service.pendingCount(Role::NVCT), std::size_t{1}, "NVCT pending == 1");
    expectTrue(service.canUndo(Role::NVDH) && service.canUndo(Role::NVCT), "both roles canUndo");

    // Hoàn tác NVDH lần 1 -> phải chạy DH-2 (LIFO), không đụng NVCT
    const UndoResult r1 = service.undoLast("NVDH", "CORR-U1");
    expectTrue(r1.succeeded(), "NVDH undo #1 succeeds");
    expectEqual(execLog.back(), std::string("DH-2"), "LIFO pops DH-2 first");
    expectEqual(service.pendingCount(Role::NVDH), std::size_t{1}, "NVDH pending == 1");
    expectEqual(service.pendingCount(Role::NVCT), std::size_t{1}, "NVCT untouched");

    // Hoàn tác NVCT -> chạy CT-1
    clock.advanceMinutes(1);
    const UndoResult r2 = service.undoLast("NVCT", "CORR-U2");
    expectTrue(r2.succeeded(), "NVCT undo #1 succeeds");
    expectEqual(execLog.back(), std::string("CT-1"), "NVCT pops CT-1");
    expectTrue(!service.canUndo(Role::NVCT), "NVCT stack now empty");

    // Hoàn tác NVDH lần 2 -> chạy DH-1
    clock.advanceMinutes(1);
    const UndoResult r3 = service.undoLast("NVDH", "CORR-U3");
    expectTrue(r3.succeeded(), "NVDH undo #2 succeeds");
    expectEqual(execLog.back(), std::string("DH-1"), "LIFO pops DH-1 second");
    expectTrue(!service.canUndo(Role::NVDH), "NVDH stack now empty");

    expectEqual(repo.commitCount, 3, "3 commits executed");
    expectEqual(repo.rollbackCount, 0, "0 rollbacks");
    expectEqual(logger.entryCount(), std::size_t{3}, "3 audit entries recorded");

    std::cout << "[GROUP] UndoService LIFO & independent stacks: done\n";
}

// Nhóm 2: EC1 (stack trống) và EC3 (mã vai trò thiếu/sai)
void testEmptyStackAndInvalidRole() {
    StubRepo repo;
    FakeClock clock(DateTime(2026, 12, 20, 0, 15, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    UndoService service(repo, auditLog);

    // EC1: stack trống
    const UndoResult emptyRes = service.undoLast("NVDH", "CORR-E1");
    expectTrue(!emptyRes.succeeded(), "EC1 empty stack returns failure");
    expectEqual(repo.beginCount, 0, "EC1 does not open transaction");

    // EC3: thiếu mã vai trò
    const UndoResult missingRole = service.undoLast("", "CORR-E2");
    expectTrue(!missingRole.succeeded(), "EC3 empty role returns failure");

    // EC3: sai mã vai trò
    const UndoResult badRole = service.undoLast("ADMIN", "CORR-E3");
    expectTrue(!badRole.succeeded(), "EC3 invalid role returns failure");

    // EC3: mã vai trò toàn khoảng trắng (P1-09: không được ném ngoại lệ ở AffectedObjectChange)
    const UndoResult blankRole = service.undoLast("   ", "CORR-E4");
    expectTrue(!blankRole.succeeded(), "EC3 whitespace-only role returns failure");

    const auto logs = logger.readAll();
    expectEqual(logs.size(), std::size_t{4}, "all 4 rejections logged");
    expectEqual(logs[1].roleCode(), std::string(""), "empty rawRoleCode preserved in AuditLog");
    expectEqual(logs[2].roleCode(), std::string("ADMIN"), "invalid rawRoleCode preserved in AuditLog");
    expectEqual(logs[3].roleCode(), std::string("   "), "whitespace rawRoleCode preserved in AuditLog");

    std::cout << "[GROUP] UndoService EC1 & EC3 boundaries: done\n";
}

// Nhóm 3: Vi phạm đăng ký, rollback khi lỗi, giữ nguyên đỉnh stack và EC-17
void testViolationsRollbackAndEc17() {
    StubRepo repo;
    FakeClock clock(DateTime(2026, 12, 20, 0, 20, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    UndoService service(repo, auditLog);
    std::vector<std::string> execLog;

    // 3a. Đăng ký nullptr hoặc sai vai trò
    expectThrowsInvalidArgument(
        [&]() { service.registerCommand(Role::NVDH, nullptr); },
        "registerCommand nullptr rejected");
    expectThrowsInvalidArgument(
        [&]() {
            service.registerCommand(Role::NVDH, std::make_unique<StubCommand>(
                Role::NVCT, UndoableOperationType::CreateAdjustment, "BAD", execLog));
        },
        "registerCommand mismatched role rejected");
    expectThrowsInvalidArgument(
        [&]() { (void)service.undoLast("NVDH", "   "); },
        "undoLast blank correlationId rejected");

    // 3b. Command trả failure -> rollback & giữ nguyên đỉnh stack
    service.registerCommand(Role::NVDH, std::make_unique<StubCommand>(
        Role::NVDH, UndoableOperationType::RecordSurcharge, "FAIL-CMD", execLog, StubMode::ReturnFailure));
    const UndoResult failCmdRes = service.undoLast("NVDH", "CORR-R1");
    expectTrue(!failCmdRes.succeeded(), "command failure propagated");
    expectEqual(service.pendingCount(Role::NVDH), std::size_t{1}, "command stays on stack after failure");
    expectEqual(repo.rollbackCount, 1, "rollback called on command failure");
    expectEqual(repo.commitCount, 0, "no commit on command failure");

    // 3c. Command ném ngoại lệ -> rollback & giữ nguyên đỉnh stack
    service.registerCommand(Role::NVDH, std::make_unique<StubCommand>(
        Role::NVDH, UndoableOperationType::RecordSurcharge, "THROW-CMD", execLog, StubMode::ThrowException));
    const UndoResult throwRes = service.undoLast("NVDH", "CORR-R2");
    expectTrue(!throwRes.succeeded(), "command exception converted to failure");
    expectEqual(service.pendingCount(Role::NVDH), std::size_t{2}, "throwing command stays on stack");
    expectEqual(repo.rollbackCount, 2, "rollback called on command exception");

    // 3d. repository.commit() ném ngoại lệ -> rollback & giữ nguyên đỉnh stack
    service.registerCommand(Role::NVCT, std::make_unique<StubCommand>(
        Role::NVCT, UndoableOperationType::CreateDraftDebitNote, "COMMIT-FAIL", execLog, StubMode::Succeed));
    repo.throwOnCommit = true;
    const UndoResult commitFailRes = service.undoLast("NVCT", "CORR-R3");
    repo.throwOnCommit = false;
    expectTrue(!commitFailRes.succeeded(), "commit exception returns new failure UndoResult");
    expectEqual(service.pendingCount(Role::NVCT), std::size_t{1}, "command stays on stack when commit fails");
    expectEqual(repo.rollbackCount, 3, "rollback called when commit fails");

    // 3e. EC-17: commit thành công nhưng AuditLog append thất bại -> không báo thành công giả
    logger.setFailNextAppend(true);
    const UndoResult ec17Res = service.undoLast("NVCT", "CORR-EC17");
    expectTrue(!ec17Res.succeeded(), "EC-17 returns failure when audit append fails");
    expectEqual(service.pendingCount(Role::NVCT), std::size_t{0}, "committed command popped to prevent double-undo");
    expectEqual(repo.commitCount, 1, "repository commit succeeded");

    // 3f. EC-17 trên các nhánh bị từ chối: recordFailure() trả false phải được phản ánh trong rejectionReason
    const std::size_t countBefore = logger.readAll().size();

    logger.setFailNextAppend(true);
    const UndoResult ec17Empty = service.undoLast("NVCT", "CORR-EC17-EMPTY");
    expectTrue(!ec17Empty.succeeded(), "EC-17 empty stack returns failure");
    expectTrue(ec17Empty.rejectionReason().find("Undo stack is empty") != std::string::npos,
               "EC-17 empty stack preserves original rejection reason");
    expectTrue(ec17Empty.rejectionReason().find("EC-17") != std::string::npos,
               "EC-17 empty stack reports audit append failure");
    expectEqual(logger.readAll().size(), countBefore, "EC-17 empty stack does not add audit entry");

    logger.setFailNextAppend(true);
    const UndoResult ec17BadRole = service.undoLast("ADMIN", "CORR-EC17-ROLE");
    expectTrue(!ec17BadRole.succeeded(), "EC-17 invalid role returns failure");
    expectTrue(ec17BadRole.rejectionReason().find("Invalid or missing role code") != std::string::npos,
               "EC-17 invalid role preserves original rejection reason");
    expectTrue(ec17BadRole.rejectionReason().find("EC-17") != std::string::npos,
               "EC-17 invalid role reports audit append failure");
    expectEqual(logger.readAll().size(), countBefore, "EC-17 invalid role does not add audit entry");

    service.registerCommand(Role::NVCT, std::make_unique<StubCommand>(
        Role::NVCT, UndoableOperationType::CreateAdjustment, "FAIL-EC17", execLog, StubMode::ReturnFailure));
    logger.setFailNextAppend(true);
    const UndoResult ec17CmdFail = service.undoLast("NVCT", "CORR-EC17-CMD");
    expectTrue(!ec17CmdFail.succeeded(), "EC-17 command failure returns failure");
    expectEqual(service.pendingCount(Role::NVCT), std::size_t{1},
                "EC-17 command failure keeps command on stack");
    expectTrue(ec17CmdFail.rejectionReason().find("EC-17") != std::string::npos,
               "EC-17 command failure reports audit append failure");
    expectTrue(ec17CmdFail.rejectionReason() != "EC-17",
               "EC-17 command failure keeps original rejection reason");
    expectEqual(logger.readAll().size(), countBefore, "EC-17 command failure does not add audit entry");

    std::cout << "[GROUP] UndoService violations, rollback & EC-17: done\n";
}

} // namespace

int main() {
    std::cout << "=== Running UndoServiceTest ===\n";
    testIndependentStacksAndLifo();
    testEmptyStackAndInvalidRole();
    testViolationsRollbackAndEc17();
    std::cout << "=== SUMMARY: " << g_passed << " passed, " << g_failed << " failed ===\n";
    return g_failed == 0 ? 0 : 1;
}
