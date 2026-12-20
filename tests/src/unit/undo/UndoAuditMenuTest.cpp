#include "domain/audit/AuditLog.h"
#include "domain/common/DateTime.h"
#include "domain/common/Role.h"
#include "domain/interfaces/IDataRepository.h"
#include "domain/undo/IUndoableCommand.h"
#include "domain/undo/UndoService.h"
#include "fakes/FakeAuditLogger.h"
#include "infrastructure/clock/SimulatedClock.h"
#include "infrastructure/clock/SystemClock.h"
#include "presentation/undo/UndoAuditMenu.h"

#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

int gPassed = 0;
int gFailed = 0;

void check(bool condition, const std::string& label) {
    if (condition) {
        ++gPassed;
    } else {
        ++gFailed;
        std::cerr << "[FAIL] " << label << '\n';
    }
}

bool contains(const std::string& haystack, const std::string& needle) {
    return haystack.find(needle) != std::string::npos;
}

// Repository tối thiểu chỉ phục vụ test cô lập UndoAuditMenu (không phụ thuộc Infrastructure/File).
class MenuStubRepository final : public logistics::IDataRepository {
public:
    void beginTransaction() override {
        if (inTx_) {
            throw std::logic_error("Transaction already active");
        }
        inTx_ = true;
    }
    void commit() override {
        if (!inTx_) {
            throw std::logic_error("No active transaction");
        }
        inTx_ = false;
    }
    void rollback() override { inTx_ = false; }
    bool isInTransaction() const noexcept override { return inTx_; }

    logistics::Customer* findCustomerById(const std::string&) override { return nullptr; }
    const logistics::Customer* findCustomerById(const std::string&) const override { return nullptr; }
    bool existsCustomer(const std::string&) const override { return false; }
    std::vector<const logistics::Customer*> getAllCustomers() const override { return {}; }
    void saveCustomer(const logistics::Customer&) override {}

    logistics::Booking* findBookingById(const std::string&) override { return nullptr; }
    const logistics::Booking* findBookingById(const std::string&) const override { return nullptr; }
    bool existsBooking(const std::string&) const override { return false; }
    std::vector<const logistics::Booking*> getAllBookings() const override { return {}; }
    void saveBooking(const logistics::Booking&) override {}

    logistics::Shipment* findShipmentById(const std::string&) override { return nullptr; }
    const logistics::Shipment* findShipmentById(const std::string&) const override { return nullptr; }
    bool existsShipment(const std::string&) const override { return false; }
    std::vector<const logistics::Shipment*> getAllShipments() const override { return {}; }
    void saveShipment(const logistics::Shipment&) override {}

    logistics::CustomerOperation* findCustomerOperationById(const std::string&) override { return nullptr; }
    const logistics::CustomerOperation* findCustomerOperationById(const std::string&) const override { return nullptr; }
    bool existsCustomerOperation(const std::string&) const override { return false; }
    std::vector<const logistics::CustomerOperation*> getAllCustomerOperations() const override { return {}; }
    void saveCustomerOperation(const logistics::CustomerOperation&) override {}

    logistics::Container* findContainerById(const std::string&) override { return nullptr; }
    const logistics::Container* findContainerById(const std::string&) const override { return nullptr; }
    bool existsContainer(const std::string&) const override { return false; }
    std::vector<const logistics::Container*> getAllContainers() const override { return {}; }
    void saveContainer(const logistics::Container&) override {}

    logistics::DebitNote* findDebitNoteById(const std::string&) override { return nullptr; }
    const logistics::DebitNote* findDebitNoteById(const std::string&) const override { return nullptr; }
    bool existsDebitNote(const std::string&) const override { return false; }
    std::vector<const logistics::DebitNote*> getAllDebitNotes() const override { return {}; }
    void addDebitNote(std::unique_ptr<logistics::DebitNote>) override {}
    bool removeDraftDebitNote(const std::string&) override { return false; }

    logistics::ShippingLine* findShippingLineById(const std::string&) override { return nullptr; }
    const logistics::ShippingLine* findShippingLineById(const std::string&) const override { return nullptr; }
    bool existsShippingLine(const std::string&) const override { return false; }
    std::vector<const logistics::ShippingLine*> getAllShippingLines() const override { return {}; }
    void saveShippingLine(const logistics::ShippingLine&) override {}

    logistics::ShippingRoute* findShippingRouteById(const std::string&) override { return nullptr; }
    const logistics::ShippingRoute* findShippingRouteById(const std::string&) const override { return nullptr; }
    bool existsShippingRoute(const std::string&) const override { return false; }
    std::vector<const logistics::ShippingRoute*> getAllShippingRoutes() const override { return {}; }
    void saveShippingRoute(const logistics::ShippingRoute&) override {}

    logistics::Tariff* findTariffById(const std::string&) override { return nullptr; }
    const logistics::Tariff* findTariffById(const std::string&) const override { return nullptr; }
    bool existsTariff(const std::string&) const override { return false; }
    std::vector<const logistics::Tariff*> getAllTariffs() const override { return {}; }
    void saveTariff(const logistics::Tariff&) override {}

private:
    bool inTx_ = false;
};

class MenuStubCommand final : public logistics::IUndoableCommand {
public:
    MenuStubCommand(logistics::Role role,
                    logistics::UndoableOperationType opType,
                    std::string objectType,
                    std::string objectId,
                    std::string beforeVal,
                    std::string afterVal)
        : role_(role),
          opType_(opType),
          objectType_(std::move(objectType)),
          objectId_(std::move(objectId)),
          beforeVal_(std::move(beforeVal)),
          afterVal_(std::move(afterVal)) {}

    logistics::Role allowedRole() const noexcept override { return role_; }
    logistics::UndoableOperationType operationType() const noexcept override { return opType_; }
    std::string description() const override { return "MenuStub:" + objectId_; }

    logistics::UndoResult undo() override {
        return logistics::UndoResult::success(
            "STUB_UNDO_" + objectId_,
            {logistics::AffectedObjectChange(objectType_, objectId_, beforeVal_, afterVal_)});
    }

private:
    logistics::Role role_;
    logistics::UndoableOperationType opType_;
    std::string objectType_;
    std::string objectId_;
    std::string beforeVal_;
    std::string afterVal_;
};

// Nhóm 1: Kịch bản hợp lệ (status, Undo NVDH/NVCT, xem & tra cứu Audit, điều khiển SimulatedClock)
void testValidFlows() {
    using namespace logistics;

    MenuStubRepository repo;
    SimulatedClock clock(DateTime(2026, 12, 20, 8, 0, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    UndoService undoService(repo, auditLog);
    UndoAuditMenu menu(undoService, auditLog, clock, &clock);

    undoService.reserveCapacity(Role::NVDH);
    undoService.registerCommand(
        Role::NVDH,
        std::make_unique<MenuStubCommand>(
            Role::NVDH,
            UndoableOperationType::RecordSurcharge,
            "Shipment",
            "SHP-01",
            "SUR:1",
            "SUR:0"));

    undoService.reserveCapacity(Role::NVCT);
    undoService.registerCommand(
        Role::NVCT,
        std::make_unique<MenuStubCommand>(
            Role::NVCT,
            UndoableOperationType::CreateDraftDebitNote,
            "DebitNote",
            "DN-01",
            "DRAFT",
            ""));

    // Kiểm tra các hàm hiển thị trực tiếp
    {
        std::ostringstream out;
        menu.showUndoStatus("NVDH", out);
        check(contains(out.str(), "NVDH: 1 (co the Undo)"), "valid: showUndoStatus NVDH=1");
        check(contains(out.str(), "NVCT: 1 (co the Undo)"), "valid: showUndoStatus NVCT=1");
    }
    {
        std::ostringstream out;
        menu.showClockStatus(out);
        check(contains(out.str(), "Demo (SimulatedClock)"), "valid: showClockStatus demo mode");
        check(contains(out.str(), "2026-12-20 08:00:00"), "valid: showClockStatus initial time");
    }

    // Kịch bản tương tác NVDH: xem status (1), Undo (2), xem toàn bộ (3), tìm corr (4), tìm obj (5),
    // xem giờ (6), tiến ngày/giờ/phút/mốc cụ thể (7), thoát (0)
    std::istringstream nvdhIn(
        "1\n"
        "2\nCORR-NVDH-1\n"
        "3\n"
        "4\nCORR-NVDH-1\n"
        "5\nSHP-01\n"
        "6\n"
        "7\n1\n2\n"
        "7\n2\n3\n"
        "7\n3\n15\n"
        "7\n4\n2026-12-25 09:30:00\n"
        "0\n");
    std::ostringstream nvdhOut;
    menu.run("NVDH", nvdhIn, nvdhOut);

    const std::string text = nvdhOut.str();
    check(undoService.pendingCount(Role::NVDH) == 0, "valid: NVDH stack decremented to 0");
    check(undoService.pendingCount(Role::NVCT) == 1, "valid: NVCT stack untouched");
    check(contains(text, "HOAN TAC THANH CONG [STUB_UNDO_SHP-01]"), "valid: NVDH undo succeeded output");
    check(contains(text, "THANH CONG"), "valid: Audit view prints THANH CONG");
    check(contains(text, "CORR-NVDH-1"), "valid: lookup by correlationId shows entry");
    check(contains(text, "Shipment:SHP-01"), "valid: lookup by objectId shows object");
    check(contains(text, "2026-12-22 08:00:00"), "valid: advanceDays(+2)");
    check(contains(text, "2026-12-22 11:00:00"), "valid: advanceHours(+3)");
    check(contains(text, "2026-12-22 11:15:00"), "valid: advanceMinutes(+15)");
    check(contains(text, "2026-12-25 09:30:00"), "valid: advanceTo target");
    check(clock.now() == DateTime(2026, 12, 25, 9, 30, 0), "valid: clock updated to exact target");

    // Kịch bản NVCT Undo CreateDraftDebitNote (afterValue == "")
    std::istringstream nvctIn("2\nCORR-NVCT-1\n0\n");
    std::ostringstream nvctOut;
    menu.run("NVCT", nvctIn, nvctOut);
    check(undoService.pendingCount(Role::NVCT) == 0, "valid: NVCT stack decremented to 0");
    check(contains(nvctOut.str(), "HOAN TAC THANH CONG [STUB_UNDO_DN-01]"), "valid: NVCT undo succeeded");
    check(auditLog.getAllEntries().size() == 2, "valid: 2 audit entries recorded");
}

// Nhóm 2: Kịch bản biên (log rỗng, tìm không thấy, Undo stack rỗng EC1, lựa chọn sai, EOF, SystemClock)
void testBoundaryCases() {
    using namespace logistics;

    MenuStubRepository repo;
    SystemClock sysClock;
    FakeAuditLogger logger;
    AuditLog auditLog(sysClock, logger);
    UndoService undoService(repo, auditLog);
    UndoAuditMenu menu(undoService, auditLog, sysClock, nullptr);

    {
        std::ostringstream out;
        menu.showAuditEntries({}, out);
        check(contains(out.str(), "Khong co ban ghi nhat ky nao."), "boundary: empty audit notice");
    }

    // Chế độ SystemClock: option 6 xem giờ, option 7 bị chặn, option 2 stack trống (EC1),
    // option 4/5 không thấy, option 99/abc báo không hợp lệ, CRLF \r\n được xử lý sạch, rồi thoát 0
    std::istringstream in(
        "6\r\n"
        "7\r\n"
        "2\r\nCORR-EMPTY\r\n"
        "4\r\nNO-SUCH-CORR\r\n"
        "5\r\nNO-SUCH-OBJ\r\n"
        "99\r\n"
        "abc\r\n"
        "0\r\n");
    std::ostringstream out;
    menu.run("NVDH", in, out);

    const std::string text = out.str();
    check(contains(text, "Thuc thi (SystemClock)"), "boundary: SystemClock mode shown");
    check(contains(text, "khong cho phep tua dong ho"), "boundary: SystemClock blocks advance");
    check(contains(text, "BI TU CHOI"), "boundary: empty undo stack rejected (EC1)");
    check(contains(text, "Lua chon khong hop le."), "boundary: invalid menu options handled");
    check(auditLog.findByCorrelationId("CORR-EMPTY").size() == 1, "boundary: EC1 logged in audit");
    check(!auditLog.findByCorrelationId("CORR-EMPTY").front().succeeded(), "boundary: EC1 marked failed");

    // Kiểm tra EOF ngay giữa luồng nhập (không lặp vô hạn)
    std::istringstream eofIn("");
    std::ostringstream eofOut;
    menu.run("NVDH", eofIn, eofOut);
    check(contains(eofOut.str(), "YCTC5"), "boundary: EOF exits cleanly after printing header");

    // Kiểm tra EOF khi đang chờ correlationId ở lựa chọn 2
    std::istringstream eofMidIn("2\n");
    std::ostringstream eofMidOut;
    menu.run("NVDH", eofMidIn, eofMidOut);
    check(contains(eofMidOut.str(), "Da huy thao tac"), "boundary: EOF mid-undo cancels safely");
}

// Nhóm 3: Cố tình vi phạm (mã vai trò sai/rỗng EC3, correlationId trống, tham số đồng hồ sai/lùi)
void testViolationCases() {
    using namespace logistics;

    MenuStubRepository repo;
    SimulatedClock clock(DateTime(2026, 12, 20, 10, 0, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    UndoService undoService(repo, auditLog);
    UndoAuditMenu menu(undoService, auditLog, clock, &clock);

    undoService.reserveCapacity(Role::NVDH);
    undoService.registerCommand(
        Role::NVDH,
        std::make_unique<MenuStubCommand>(
            Role::NVDH,
            UndoableOperationType::AllocateContainer,
            "Container",
            "CONT-01",
            "IN_USE",
            "AVAILABLE"));

    // Vai trò sai "ADMIN" và rỗng "" phải truyền thẳng xuống UndoService (EC3) và bảo toàn rawRoleCode
    {
        std::istringstream in("2\nCORR-BAD-ROLE\n0\n");
        std::ostringstream out;
        menu.run("ADMIN", in, out);
        check(contains(out.str(), "BI TU CHOI"), "violation: invalid role ADMIN rejected");
        check(undoService.pendingCount(Role::NVDH) == 1, "violation: stack unchanged for ADMIN");
        const auto entries = auditLog.findByCorrelationId("CORR-BAD-ROLE");
        check(entries.size() == 1 && entries.front().roleCode() == "ADMIN",
              "violation: raw role code ADMIN preserved in audit");
    }
    {
        std::istringstream in("2\nCORR-BLANK-ROLE\n0\n");
        std::ostringstream out;
        menu.run("", in, out);
        check(contains(out.str(), "BI TU CHOI"), "violation: empty role rejected");
        const auto entries = auditLog.findByCorrelationId("CORR-BLANK-ROLE");
        check(entries.size() == 1 && entries.front().roleCode().empty(),
              "violation: empty raw role preserved in audit");
    }

    // correlationId rỗng bị bắt ngoại lệ an toàn, không làm vỡ chương trình hoặc mất Command trên stack
    {
        std::istringstream in("2\n   \n0\n");
        std::ostringstream out;
        menu.run("NVDH", in, out);
        check(contains(out.str(), "Loi hoan tac:"), "violation: blank correlationId handled");
        check(undoService.pendingCount(Role::NVDH) == 1, "violation: stack intact after blank correlationId");
    }

    // Điều khiển đồng hồ sai: số âm, chuỗi rác "5abc", ngày sai định dạng, tua lùi
    {
        std::istringstream in(
            "7\n1\n-1\n"
            "7\n2\n5abc\n"
            "7\n3\n 10\n"
            "7\n4\n2026-99-99\n"
            "7\n4\n2026-12-19 00:00:00\n"
            "0\n");
        std::ostringstream out;
        menu.run("NVDH", in, out);
        const std::string text = out.str();
        check(contains(text, "Loi dieu khien dong ho:"), "violation: negative/backward clock error reported");
        check(contains(text, "Gia tri so nguyen khong hop le"), "violation: malformed integer rejected");
        check(clock.now() == DateTime(2026, 12, 20, 10, 0, 0),
              "violation: SimulatedClock unchanged after all invalid commands");
    }
}

} // namespace

int main() {
    testValidFlows();
    testBoundaryCases();
    testViolationCases();

    std::cout << "UndoAuditMenuTest: " << gPassed << " passed, " << gFailed << " failed\n";
    return (gFailed == 0) ? 0 : 1;
}
