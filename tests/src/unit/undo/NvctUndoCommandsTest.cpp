#include "domain/audit/AuditLog.h"
#include "domain/documents/AdjustmentNote.h"
#include "domain/documents/DebitNote.h"
#include "domain/fees/Money.h"
#include "domain/undo/UndoService.h"
#include "domain/undo/commands/CreateAdjustmentCommand.h"
#include "domain/undo/commands/CreateDraftDebitNoteCommand.h"
#include "fakes/FakeAuditLogger.h"
#include "fakes/FakeClock.h"

#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using logistics::AdjustmentNote;
using logistics::AuditActionKind;
using logistics::AuditLog;
using logistics::Booking;
using logistics::Container;
using logistics::CreateAdjustmentCommand;
using logistics::CreateDraftDebitNoteCommand;
using logistics::Customer;
using logistics::CustomerOperation;
using logistics::DateTime;
using logistics::DebitNote;
using logistics::DebitNoteFeeItem;
using logistics::FakeAuditLogger;
using logistics::FakeClock;
using logistics::IDataRepository;
using logistics::Money;
using logistics::Role;
using logistics::Shipment;
using logistics::ShippingLine;
using logistics::ShippingRoute;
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

// Repository giả lập trong RAM sở hữu DebitNote qua std::unique_ptr.
class InMemoryNvctRepo final : public IDataRepository {
public:
    std::map<std::string, std::unique_ptr<DebitNote>> debitNotes;
    int commitCount = 0;
    int rollbackCount = 0;
    bool inTransaction = false;

    void beginTransaction() override { inTransaction = true; }
    void commit() override { ++commitCount; inTransaction = false; }
    void rollback() override { ++rollbackCount; inTransaction = false; }
    bool isInTransaction() const noexcept override { return inTransaction; }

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

void testCreateDraftDebitNoteCommand() {
    const DateTime t0(2026, 12, 20, 0, 50, 0);
    InMemoryNvctRepo repo;
    FakeClock clock(t0);
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    UndoService undoService(repo, auditLog);

    expectThrowsInvalidArgument(
        [&]() { (void)CreateDraftDebitNoteCommand(repo, "   "); },
        "CreateDraftDebitNoteCommand blank id rejected");

    // Hợp lệ: xóa DebitNote nháp không có phiếu điều chỉnh -> AuditActionKind::Delete với afterValue == ""
    repo.addDebitNote(std::make_unique<DebitNote>(
        "DN-DRAFT-1", "SH-1", t0,
        std::vector<DebitNoteFeeItem>{DebitNoteFeeItem("FEE-1", "Freight", Money(5000000))}
    ));
    undoService.reserveCapacity(Role::NVCT);
    undoService.registerCommand(Role::NVCT, std::make_unique<CreateDraftDebitNoteCommand>(
        repo, "DN-DRAFT-1"));
    const UndoResult ok = undoService.undoLast("NVCT", "CORR-DN-1");
    expectTrue(ok.succeeded(), "CreateDraftDebitNoteCommand undo succeeds");
    expectTrue(!repo.existsDebitNote("DN-DRAFT-1"), "draft DebitNote removed");
    const auto logs = logger.readAll();
    expectEqual(logs.size(), std::size_t{1}, "AuditLog recorded draft deletion");
    expectTrue(logs[0].actionKind() == AuditActionKind::Delete, "AuditActionKind is Delete");
    expectEqual(logs[0].affectedObjects()[0].afterValue(), std::string(""), "afterValue is empty");

    // Vi phạm 1: DebitNote không tồn tại (C-46)
    CreateDraftDebitNoteCommand missingCmd(repo, "DN-404");
    const UndoResult rMissing = missingCmd.undo();
    expectTrue(!rMissing.succeeded(), "missing DebitNote returns failure");
    expectEqual(rMissing.affectedObjects()[0].beforeValue(), std::string(""), "missing empty before");
    expectEqual(rMissing.affectedObjects()[0].afterValue(), std::string(""), "missing empty after");

    // Vi phạm 2: DebitNote nháp đang có AdjustmentNote -> canRevokeDraft() == false
    auto dnWithAdj = std::make_unique<DebitNote>(
        "DN-DRAFT-2", "SH-2", t0,
        std::vector<DebitNoteFeeItem>{DebitNoteFeeItem("FEE-1", "Freight", Money(5000000))}
    );
    dnWithAdj->addAdjustment(AdjustmentNote(
        "ADJ-1", "DN-DRAFT-2", "FEE-1", -500000, Money(5000000), "Discount", t0.addMinutes(5)));
    repo.addDebitNote(std::move(dnWithAdj));
    CreateDraftDebitNoteCommand blockedAdj(repo, "DN-DRAFT-2");
    expectTrue(!blockedAdj.undo().succeeded(), "blocked while adjustment exists");
    expectTrue(repo.existsDebitNote("DN-DRAFT-2"), "DN-DRAFT-2 kept intact");

    // Vi phạm 3: DebitNote đã phát hành (C-40)
    DebitNote issued = repo.findDebitNoteById("DN-DRAFT-2")->createIssuedSnapshot("DN-ISSUED-2", t0.addHours(1));
    repo.addDebitNote(std::make_unique<DebitNote>(std::move(issued)));
    CreateDraftDebitNoteCommand blockedIssued(repo, "DN-ISSUED-2");
    expectTrue(!blockedIssued.undo().succeeded(), "blocked on issued DebitNote (C-40)");
    expectTrue(repo.existsDebitNote("DN-ISSUED-2"), "DN-ISSUED-2 kept intact");

    std::cout << "[GROUP] CreateDraftDebitNoteCommand tests: done\n";
}

void testCreateAdjustmentCommand() {
    const DateTime t0(2026, 12, 20, 1, 0, 0);
    InMemoryNvctRepo repo;
    FakeClock clock(t0);
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    UndoService undoService(repo, auditLog);

    expectThrowsInvalidArgument(
        [&]() { (void)CreateAdjustmentCommand(repo, "", "ADJ-1"); },
        "CreateAdjustmentCommand blank debitNoteId rejected");
    expectThrowsInvalidArgument(
        [&]() { (void)CreateAdjustmentCommand(repo, "DN-1", "  "); },
        "CreateAdjustmentCommand blank adjustmentId rejected");

    // Hợp lệ: thêm 2 AdjustmentNote cùng khoản phí, hoàn tác LIFO trả lại đúng tổng tiền hiệu lực (C-36)
    auto dn = std::make_unique<DebitNote>(
        "DN-DRAFT-10", "SH-10", t0,
        std::vector<DebitNoteFeeItem>{DebitNoteFeeItem("FEE-1", "Freight", Money(5000000))}
    );
    dn->addAdjustment(AdjustmentNote(
        "ADJ-1", "DN-DRAFT-10", "FEE-1", -200000, Money(5000000), "First discount", t0.addMinutes(5)));
    dn->addAdjustment(AdjustmentNote(
        "ADJ-2", "DN-DRAFT-10", "FEE-1", -500000, Money(5000000), "Second discount", t0.addMinutes(10)));
    repo.addDebitNote(std::move(dn));

    expectEqual(repo.findDebitNoteById("DN-DRAFT-10")->calculateAdjustedTotal().getValue(),
                std::int64_t{4500000}, "initial adjusted total is 4500000");

    undoService.reserveCapacity(Role::NVCT);
    undoService.registerCommand(Role::NVCT, std::make_unique<CreateAdjustmentCommand>(
        repo, "DN-DRAFT-10", "ADJ-1"));
    undoService.reserveCapacity(Role::NVCT);
    undoService.registerCommand(Role::NVCT, std::make_unique<CreateAdjustmentCommand>(
        repo, "DN-DRAFT-10", "ADJ-2"));

    // Hoàn tác ADJ-2 -> quay về hiệu lực của ADJ-1 (4800000)
    const UndoResult r1 = undoService.undoLast("NVCT", "CORR-ADJ-1");
    expectTrue(r1.succeeded(), "undo ADJ-2 succeeds");
    expectEqual(repo.findDebitNoteById("DN-DRAFT-10")->calculateAdjustedTotal().getValue(),
                std::int64_t{4800000}, "total reverts to ADJ-1 effective amount");

    // Hoàn tác ADJ-1 -> quay về giá trị gốc (5000000) và có thể thu hồi nháp
    const UndoResult r2 = undoService.undoLast("NVCT", "CORR-ADJ-2");
    expectTrue(r2.succeeded(), "undo ADJ-1 succeeds");
    expectEqual(repo.findDebitNoteById("DN-DRAFT-10")->calculateAdjustedTotal().getValue(),
                std::int64_t{5000000}, "total reverts to original amount");
    expectTrue(repo.findDebitNoteById("DN-DRAFT-10")->canRevokeDraft(), "draft now revocable");

    // Vi phạm: DebitNote không tồn tại, AdjustmentNote không tồn tại, DebitNote đã phát hành
    CreateAdjustmentCommand missingDn(repo, "DN-404", "ADJ-1");
    expectTrue(!missingDn.undo().succeeded(), "missing DebitNote returns failure");

    CreateAdjustmentCommand missingAdj(repo, "DN-DRAFT-10", "ADJ-404");
    expectTrue(!missingAdj.undo().succeeded(), "missing AdjustmentNote returns failure");

    DebitNote issued = repo.findDebitNoteById("DN-DRAFT-10")->createIssuedSnapshot("DN-ISSUED-10", t0.addHours(1));
    repo.addDebitNote(std::make_unique<DebitNote>(std::move(issued)));
    CreateAdjustmentCommand issuedCmd(repo, "DN-ISSUED-10", "ADJ-1");
    expectTrue(!issuedCmd.undo().succeeded(), "blocked on issued DebitNote (C-40)");

    std::cout << "[GROUP] CreateAdjustmentCommand tests: done\n";
}

} // namespace

int main() {
    std::cout << "=== Running NvctUndoCommandsTest ===\n";
    testCreateDraftDebitNoteCommand();
    testCreateAdjustmentCommand();
    std::cout << "=== SUMMARY: " << g_passed << " passed, " << g_failed << " failed ===\n";
    return g_failed == 0 ? 0 : 1;
}
