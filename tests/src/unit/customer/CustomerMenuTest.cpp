#include "domain/audit/AuditLog.h"
#include "domain/booking/Booking.h"
#include "domain/booking/CargoItem.h"
#include "domain/booking/Shipment.h"
#include "domain/common/DateTime.h"
#include "domain/customer/Customer.h"
#include "domain/customer/CustomerOperation.h"
#include "domain/customer/CustomerOperationQueryService.h"
#include "domain/customer/CustomerOperationService.h"
#include "domain/customer/CustomerProfileService.h"
#include "domain/documents/DebitNote.h"
#include "domain/fees/Money.h"
#include "domain/interfaces/IDataRepository.h"
#include "fakes/FakeAuditLogger.h"
#include "fakes/FakeClock.h"
#include "presentation/customer/CustomerMenu.h"

#include <cstdlib>
#include <iostream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace {

using logistics::AuditLog;
using logistics::Booking;
using logistics::CargoItem;
using logistics::Customer;
using logistics::CustomerMenu;
using logistics::CustomerOperation;
using logistics::CustomerOperationQueryService;
using logistics::CustomerOperationService;
using logistics::CustomerProfileService;
using logistics::DateTime;
using logistics::DebitNote;
using logistics::DebitNoteFeeItem;
using logistics::FakeAuditLogger;
using logistics::FakeClock;
using logistics::IDataRepository;
using logistics::Money;
using logistics::Shipment;
using logistics::ShipmentStatus;

// Kiểm chứng compile-time: cấm Copy/Move và cưỡng chế ranh giới 3 tầng / C1-11.
static_assert(!std::is_copy_constructible_v<CustomerMenu>, "CustomerMenu must not be copyable");
static_assert(!std::is_copy_assignable_v<CustomerMenu>, "CustomerMenu must not be copy-assignable");
static_assert(!std::is_move_constructible_v<CustomerMenu>, "CustomerMenu must not be movable");
static_assert(!std::is_move_assignable_v<CustomerMenu>, "CustomerMenu must not be move-assignable");
static_assert(std::is_constructible_v<CustomerMenu,
                                      CustomerProfileService&,
                                      CustomerOperationQueryService&>,
              "CustomerMenu must accept CustomerProfileService& and CustomerOperationQueryService&");
static_assert(!std::is_constructible_v<CustomerMenu, IDataRepository&>,
              "CustomerMenu must not accept IDataRepository (C1-11)");
static_assert(!std::is_constructible_v<CustomerMenu, CustomerOperationService&>,
              "CustomerMenu must not accept CustomerOperationService (C1-11)");

int g_failedChecks = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << '\n';
        ++g_failedChecks;
    }
}

bool contains(const std::string& haystack, const std::string& needle) {
    return haystack.find(needle) != std::string::npos;
}

// Repository cục bộ phục vụ test cô lập CustomerMenu (không phụ thuộc Tariff.cpp / File I/O).
class MenuCustomerRepo final : public IDataRepository {
public:
    void beginTransaction() override {
        if (inTx_) {
            throw std::logic_error("Transaction already active");
        }
        snapshotCustomers_ = customers_;
        inTx_ = true;
    }
    void commit() override {
        if (!inTx_) {
            throw std::logic_error("No active transaction");
        }
        snapshotCustomers_.clear();
        inTx_ = false;
    }
    void rollback() override {
        if (inTx_) {
            customers_ = snapshotCustomers_;
            snapshotCustomers_.clear();
            inTx_ = false;
        }
    }
    bool isInTransaction() const noexcept override { return inTx_; }

    Customer* findCustomerById(const std::string& id) override {
        auto it = customers_.find(id);
        return it != customers_.end() ? &it->second : nullptr;
    }
    const Customer* findCustomerById(const std::string& id) const override {
        auto it = customers_.find(id);
        return it != customers_.end() ? &it->second : nullptr;
    }
    bool existsCustomer(const std::string& id) const override {
        return customers_.find(id) != customers_.end();
    }
    std::vector<const Customer*> getAllCustomers() const override {
        std::vector<const Customer*> out;
        for (const auto& kv : customers_) {
            out.push_back(&kv.second);
        }
        return out;
    }
    void saveCustomer(const Customer& c) override { customers_.insert_or_assign(c.getCustomerId(), c); }

    Booking* findBookingById(const std::string& id) override {
        auto it = bookings_.find(id);
        return it != bookings_.end() ? &it->second : nullptr;
    }
    const Booking* findBookingById(const std::string& id) const override {
        auto it = bookings_.find(id);
        return it != bookings_.end() ? &it->second : nullptr;
    }
    bool existsBooking(const std::string& id) const override {
        return bookings_.find(id) != bookings_.end();
    }
    std::vector<const Booking*> getAllBookings() const override {
        std::vector<const Booking*> out;
        for (const auto& kv : bookings_) {
            out.push_back(&kv.second);
        }
        return out;
    }
    void saveBooking(const Booking& b) override { bookings_.insert_or_assign(b.getBookingId(), b); }

    Shipment* findShipmentById(const std::string& id) override {
        auto it = shipments_.find(id);
        return it != shipments_.end() ? &it->second : nullptr;
    }
    const Shipment* findShipmentById(const std::string& id) const override {
        auto it = shipments_.find(id);
        return it != shipments_.end() ? &it->second : nullptr;
    }
    bool existsShipment(const std::string& id) const override {
        return shipments_.find(id) != shipments_.end();
    }
    std::vector<const Shipment*> getAllShipments() const override {
        std::vector<const Shipment*> out;
        for (const auto& kv : shipments_) {
            out.push_back(&kv.second);
        }
        return out;
    }
    void saveShipment(const Shipment& s) override { shipments_.insert_or_assign(s.getShipmentId(), s); }

    CustomerOperation* findCustomerOperationById(const std::string& id) override {
        auto it = operations_.find(id);
        return it != operations_.end() ? &it->second : nullptr;
    }
    const CustomerOperation* findCustomerOperationById(const std::string& id) const override {
        auto it = operations_.find(id);
        return it != operations_.end() ? &it->second : nullptr;
    }
    bool existsCustomerOperation(const std::string& id) const override {
        return operations_.find(id) != operations_.end();
    }
    std::vector<const CustomerOperation*> getAllCustomerOperations() const override {
        std::vector<const CustomerOperation*> out;
        for (const auto& kv : operations_) {
            out.push_back(&kv.second);
        }
        return out;
    }
    void saveCustomerOperation(const CustomerOperation& op) override {
        operations_.insert_or_assign(op.getBookingId(), op);
    }

    logistics::Container* findContainerById(const std::string&) override { return nullptr; }
    const logistics::Container* findContainerById(const std::string&) const override { return nullptr; }
    bool existsContainer(const std::string&) const override { return false; }
    std::vector<const logistics::Container*> getAllContainers() const override { return {}; }
    void saveContainer(const logistics::Container&) override {}

    DebitNote* findDebitNoteById(const std::string& id) override {
        auto it = debitNotes_.find(id);
        return it != debitNotes_.end() ? it->second.get() : nullptr;
    }
    const DebitNote* findDebitNoteById(const std::string& id) const override {
        auto it = debitNotes_.find(id);
        return it != debitNotes_.end() ? it->second.get() : nullptr;
    }
    bool existsDebitNote(const std::string& id) const override {
        return debitNotes_.find(id) != debitNotes_.end();
    }
    std::vector<const DebitNote*> getAllDebitNotes() const override {
        std::vector<const DebitNote*> out;
        for (const auto& kv : debitNotes_) {
            out.push_back(kv.second.get());
        }
        return out;
    }
    void addDebitNote(std::unique_ptr<DebitNote> note) override {
        if (note) {
            const std::string id = note->debitNoteId();
            debitNotes_[id] = std::move(note);
        }
    }
    bool removeDraftDebitNote(const std::string& id) override {
        return debitNotes_.erase(id) > 0;
    }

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
    std::unordered_map<std::string, Customer> customers_;
    std::unordered_map<std::string, Customer> snapshotCustomers_;
    std::unordered_map<std::string, Booking> bookings_;
    std::unordered_map<std::string, Shipment> shipments_;
    std::unordered_map<std::string, CustomerOperation> operations_;
    std::unordered_map<std::string, std::unique_ptr<DebitNote>> debitNotes_;
};

void seedOperationsForCustomer(MenuCustomerRepo& repo, const std::string& customerId) {
    const DateTime t0(2026, 12, 19, 8, 0, 0);
    const DateTime t1(2026, 12, 20, 8, 0, 0);
    const DateTime t2(2026, 12, 21, 8, 0, 0);
    const DateTime t3(2026, 12, 22, 8, 0, 0);

    // 1. InProgress
    Booking b1("BKG-0001", customerId, "LINE-1", "ROUTE-1", t0, t1,
               {CargoItem("Gao ST25", Money(1000000))});
    Shipment s1("BKG-0001", "LINE-1", "ROUTE-1", t0);
    CustomerOperation op1(customerId, "BKG-0001");
    repo.saveBooking(b1);
    repo.saveShipment(s1);
    repo.saveCustomerOperation(op1);

    // 2. Completed + Issued DebitNote
    Booking b2("BKG-0002", customerId, "LINE-1", "ROUTE-1", t0, t1,
               {CargoItem("Ca phe", Money(2000000))});
    Shipment s2 = Shipment::rehydrate(
        "BKG-0002", "LINE-1", "ROUTE-1", std::nullopt,
        ShipmentStatus::Completed, t0, t1, t2, t3, std::nullopt, {}, std::nullopt);
    DebitNote draft2("DRF-0002", "BKG-0002", t3,
                     {DebitNoteFeeItem("FREIGHT", "Cuoc bien", Money(5000000))});
    DebitNote issued2 = draft2.createIssuedSnapshot("DN-0002", t3);
    CustomerOperation op2(customerId, "BKG-0002");
    op2.markCompleted("DN-0002");
    repo.saveBooking(b2);
    repo.saveShipment(s2);
    repo.addDebitNote(std::make_unique<DebitNote>(std::move(issued2)));
    repo.saveCustomerOperation(op2);
}

// Nhóm 1: Kịch bản hợp lệ (NVDH tạo/cập nhật/tra cứu/liệt kê; NVCT tra cứu hồ sơ & hoạt động kèm lọc)
void testValidFlows() {
    MenuCustomerRepo repo;
    FakeClock clock(DateTime(2026, 12, 20, 9, 0, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    CustomerProfileService profileService(repo, auditLog);
    CustomerOperationQueryService queryService(repo, auditLog);
    CustomerMenu menu(profileService, queryService);

    // NVDH: tạo KH-01, tạo KH-02 (Enter correlationId), tạo KH-03 (Enter correlationId -> khác KH-02),
    // cập nhật KH-01 (cả tên & SĐT), tra cứu KH-01, liệt kê, thoát
    std::istringstream nvdhIn(
        "1\nKH-01\nNguyen Van A\n0901234567\nCORR-C1\n"
        "1\nKH-02\nTran Thi B\n0912345678\n\n"
        "1\nKH-03\nLe Van C\n0923456789\n\n"
        "2\nKH-01\ny\nNguyen Van An\ny\n0987654321\nCORR-U1\n"
        "3\nKH-01\n\n"
        "4\n\n"
        "0\n");
    std::ostringstream nvdhOut;
    menu.run("NVDH", nvdhIn, nvdhOut);

    const std::string nvdhText = nvdhOut.str();
    check(contains(nvdhText, "THANH CONG [Succeeded]"), "valid: NVDH create/update succeeded");
    check(contains(nvdhText, "Nguyen Van An"), "valid: updated fullName displayed");
    check(contains(nvdhText, "0987654321"), "valid: updated phoneNumber displayed");
    check(contains(nvdhText, "Danh sach khach hang (3 ho so)"), "valid: 3 customers listed");
    check(repo.findCustomerById("KH-01") != nullptr &&
              repo.findCustomerById("KH-01")->getFullName() == "Nguyen Van An",
          "valid: KH-01 persisted with updated name");

    // P2-5: Kiểm chứng 2 lần nhấn Enter liên tiếp tạo 2 correlationId mặc định khác nhau.
    const auto allLogs = logger.readAll();
    check(allLogs.size() >= 4 &&
              allLogs[1].correlationId() != allLogs[2].correlationId() &&
              allLogs[1].correlationId().find("CREATE_CUSTOMER-") == 0 &&
              allLogs[2].correlationId().find("CREATE_CUSTOMER-") == 0,
          "P2-5: default correlationId auto-increments uniquely across calls");

    // Gắn dữ liệu hoạt động cho KH-01 và kiểm tra NVCT tra cứu (tất cả & lọc Completed)
    seedOperationsForCustomer(repo, "KH-01");
    std::istringstream nvctIn(
        "3\nKH-01\nCORR-NVCT-FIND\n"
        "4\n\n"
        "5\nKH-01\n\nCORR-NVCT-QALL\n"
        "5\nKH-01\nCompleted\nCORR-NVCT-QCOMP\n"
        "0\n");
    std::ostringstream nvctOut;
    menu.run("NVCT", nvctIn, nvctOut);

    const std::string nvctText = nvctOut.str();
    check(contains(nvctText, "Ket qua tra cuu hoat dong khach hang [Found]"),
          "valid: NVCT query operations Found");
    check(contains(nvctText, "So hoat dong: 2"), "valid: unfiltered query shows 2 operations");
    check(contains(nvctText, "So hoat dong: 1"), "valid: Completed filter shows 1 operation");
    check(contains(nvctText, "Booking=BKG-0001"), "valid: BKG-0001 shown");
    check(contains(nvctText, "Gao ST25"), "valid: CargoItem shown");
    check(contains(nvctText, "DebitNote=(chua phat hanh)"), "valid: empty DebitNote shown");
    check(contains(nvctText, "DebitNote=DN-0002"), "valid: issued DebitNote shown");
}

// Nhóm 2: Kịch bản biên (danh sách rỗng, EmptyOperations vs CustomerNotFound, CRLF, lựa chọn sai, EOF)
void testBoundaryCases() {
    MenuCustomerRepo repo;
    FakeClock clock(DateTime(2026, 12, 20, 9, 0, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    CustomerProfileService profileService(repo, auditLog);
    CustomerOperationQueryService queryService(repo, auditLog);
    CustomerMenu menu(profileService, queryService);

    repo.saveCustomer(Customer("KH-EMPTY", "Khach Moi", "0900000001"));

    std::istringstream crlfIn(
        "5\r\nKH-EMPTY\r\n\r\n\r\n"
        "5\r\nKH-NOPE\r\n\r\n\r\n"
        "2\r\nKH-EMPTY\r\nmaybe\r\n"
        "99\r\n"
        "abc\r\n"
        "0\r\n");
    std::ostringstream crlfOut;
    menu.run("NVDH", crlfIn, crlfOut);

    const std::string text = crlfOut.str();
    check(contains(text, "[EmptyOperations]"), "boundary: EmptyOperations shown distinctly");
    check(contains(text, "[CustomerNotFound]"), "boundary: CustomerNotFound shown distinctly");
    check(contains(text, "Vui long nhap 'y' hoac 'n'"), "boundary: invalid y/n handled");
    check(contains(text, "Lua chon khong hop le."), "boundary: invalid menu choice handled");

    // Danh sách khách hàng rỗng.
    {
        MenuCustomerRepo emptyRepo;
        CustomerProfileService emptyProfile(emptyRepo, auditLog);
        CustomerOperationQueryService emptyQuery(emptyRepo, auditLog);
        CustomerMenu emptyMenu(emptyProfile, emptyQuery);
        std::istringstream in("4\n\n0\n");
        std::ostringstream out;
        emptyMenu.run("NVCT", in, out);
        check(contains(out.str(), "Khong co ho so khach hang nao."), "boundary: empty list message");
    }

    // Tiếng Việt UTF-8 kèm CRLF khi tạo và cập nhật hồ sơ khách hàng; đồng thời kiểm chứng P3-03 trim choice & correlationId.
    {
        std::istringstream utf8In(
            "  1 \r\nKH-UTF8\r\nNguyễn Thị Ánh\r\n0911223344\r\n  CORR-UTF8-C  \r\n"
            "\t2\t\r\nKH-UTF8\r\ny\r\nNguyễn Thị Ánh Dương\r\nn\r\n CORR-UTF8-U \r\n"
            "  0  \r\n");
        std::ostringstream utf8Out;
        menu.run("NVDH", utf8In, utf8Out);
        const Customer* saved = repo.findCustomerById("KH-UTF8");
        check(saved != nullptr && saved->getFullName() == "Nguyễn Thị Ánh Dương" &&
                  saved->getPhoneNumber() == "0911223344",
              "boundary: UTF-8 Vietnamese customer name preserved with CRLF and trimmed choice");
        check(auditLog.findByCorrelationId("CORR-UTF8-C").size() == 1 &&
                  auditLog.findByCorrelationId("CORR-UTF8-U").size() == 1,
              "P3-03: trimmed choice and correlationId recorded cleanly in AuditLog");
    }

    // EOF ngay đầu luồng và tại các prompt phụ (create, update y/n thứ hai, query).
    {
        std::istringstream eofIn("");
        std::ostringstream eofOut;
        menu.run("NVDH", eofIn, eofOut);
        check(contains(eofOut.str(), "QUAN LY KHACH HANG"), "boundary: EOF exits cleanly");
    }
    {
        std::istringstream eofMid("1\nKH-99\n");
        std::ostringstream eofMidOut;
        menu.run("NVDH", eofMid, eofMidOut);
        check(contains(eofMidOut.str(), "Da huy thao tac"), "boundary: EOF mid-create cancels safely");
    }
    {
        std::istringstream eofUpdYn2("2\nKH-EMPTY\nn\n");
        std::ostringstream eofUpdYn2Out;
        menu.run("NVDH", eofUpdYn2, eofUpdYn2Out);
        check(contains(eofUpdYn2Out.str(), "Da huy thao tac"),
              "boundary: EOF at second y/n prompt in update cancels safely");
    }
    {
        std::istringstream eofUpdPhone("2\nKH-EMPTY\nn\ny\n");
        std::ostringstream eofUpdPhoneOut;
        menu.run("NVDH", eofUpdPhone, eofUpdPhoneOut);
        check(contains(eofUpdPhoneOut.str(), "Da huy thao tac"),
              "boundary: EOF at new phone prompt in update cancels safely");
    }
    {
        std::istringstream eofQuery("5\nKH-EMPTY\nCompleted\n");
        std::ostringstream eofQueryOut;
        menu.run("NVCT", eofQuery, eofQueryOut);
        check(contains(eofQueryOut.str(), "Da huy thao tac"),
              "boundary: EOF at query correlationId cancels safely");
    }
}

// Nhóm 3: Cố tình vi phạm (sai vai trò truyền thẳng xuống Service & ghi AuditLog, EC1-2, EC1-13, EC1-16, blank corrId)
void testViolationCases() {
    MenuCustomerRepo repo;
    FakeClock clock(DateTime(2026, 12, 20, 10, 0, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    CustomerProfileService profileService(repo, auditLog);
    CustomerOperationQueryService queryService(repo, auditLog);
    CustomerMenu menu(profileService, queryService);

    repo.saveCustomer(Customer("KH-01", "Nguyen Van A", "0901234567"));

    // NVCT thử tạo và cập nhật -> Domain Core từ chối Unauthorized + ghi AuditLog.
    {
        std::istringstream in(
            "1\nKH-NEW\nTen\n0901234567\nCORR-NVCT-CREATE\n"
            "2\nKH-01\ny\nTen Moi\nn\nCORR-NVCT-UPDATE\n"
            "0\n");
        std::ostringstream out;
        menu.run("NVCT", in, out);
        check(contains(out.str(), "BI TU CHOI [Unauthorized]"), "violation: NVCT write rejected");
        const auto cEntries = auditLog.findByCorrelationId("CORR-NVCT-CREATE");
        check(cEntries.size() == 1 && !cEntries[0].succeeded() && cEntries[0].roleCode() == "NVCT",
              "violation: NVCT create rejection logged in AuditLog");
        const auto uEntries = auditLog.findByCorrelationId("CORR-NVCT-UPDATE");
        check(uEntries.size() == 1 && !uEntries[0].succeeded() && uEntries[0].roleCode() == "NVCT",
              "violation: NVCT update rejection logged in AuditLog");
    }

    // Vai trò sai "ADMIN" và rỗng "" phải giữ nguyên rawRoleCode trong AuditLog (C1-25, C1-26).
    {
        std::istringstream in("5\nKH-01\n\nCORR-BAD-ROLE\n0\n");
        std::ostringstream out;
        menu.run("ADMIN", in, out);
        check(contains(out.str(), "[Unauthorized]"), "violation: ADMIN query rejected");
        const auto entries = auditLog.findByCorrelationId("CORR-BAD-ROLE");
        check(entries.size() == 1 && entries[0].roleCode() == "ADMIN",
              "violation: rawRoleCode ADMIN preserved in AuditLog");
    }
    {
        std::istringstream in("3\nKH-01\nCORR-EMPTY-ROLE\n0\n");
        std::ostringstream out;
        menu.run("", in, out);
        check(contains(out.str(), "BI TU CHOI [Unauthorized]"), "violation: empty role rejected");
        const auto entries = auditLog.findByCorrelationId("CORR-EMPTY-ROLE");
        check(entries.size() == 1 && entries[0].roleCode().empty(),
              "violation: empty rawRoleCode preserved in AuditLog");
    }

    // EC1-2 (cập nhật không chọn trường nào), EC1-13 (bộ lọc trạng thái sai), blank correlationId.
    {
        std::istringstream in(
            "2\nKH-01\nn\nn\nCORR-EC1-2\n"
            "1\nKH-BADPHONE\nTen\n12345\nCORR-BAD-PHONE\n"
            "5\nKH-01\nInTransit\nCORR-EC1-13\n"
            "3\nKH-01\n   \n"
            "1\nKH-NEW2\nTen Moi\n0901234567\n  \t \n"
            "2\nKH-01\ny\nTen Sua\nn\n   \n"
            "0\n");
        std::ostringstream out;
        menu.run("NVDH", in, out);
        const std::string text = out.str();
        check(contains(text, "BI TU CHOI [InvalidInput]"), "violation: EC1-2 & bad phone rejected");
        check(contains(text, "[InvalidFilterStatus]"), "violation: EC1-13 invalid filter rejected");
        check(contains(text, "Loi tra cuu khach hang:"), "violation: blank correlationId caught safely on find");
        check(contains(text, "Loi tao khach hang:"), "violation: blank correlationId caught safely on create");
        check(contains(text, "Loi cap nhat khach hang:"), "violation: blank correlationId caught safely on update");
        check(auditLog.findByCorrelationId("CORR-EC1-13").size() == 1,
              "violation: EC1-13 logged in AuditLog");
    }

    // EC1-16: CustomerOperation Completed trỏ tới DebitNote không tồn tại -> DataInconsistency.
    {
        const DateTime t0(2026, 12, 19, 8, 0, 0);
        const DateTime t1(2026, 12, 20, 8, 0, 0);
        const DateTime t2(2026, 12, 21, 8, 0, 0);
        const DateTime t3(2026, 12, 22, 8, 0, 0);
        repo.saveBooking(Booking("BKG-BROKEN", "KH-01", "LINE-1", "ROUTE-1", t0, t1,
                                 {CargoItem("Hang", Money(1000))}));
        repo.saveShipment(Shipment::rehydrate(
            "BKG-BROKEN", "LINE-1", "ROUTE-1", std::nullopt,
            ShipmentStatus::Completed, t0, t1, t2, t3, std::nullopt, {}, std::nullopt));
        CustomerOperation brokenOp("KH-01", "BKG-BROKEN");
        brokenOp.markCompleted("DN-MISSING");
        repo.saveCustomerOperation(brokenOp);

        std::istringstream in("5\nKH-01\n\nCORR-EC1-16\n0\n");
        std::ostringstream out;
        menu.run("NVCT", in, out);
        check(contains(out.str(), "[DataInconsistency]"), "violation: EC1-16 DataInconsistency shown");
        check(auditLog.findByCorrelationId("CORR-EC1-16").size() == 1 &&
                  !auditLog.findByCorrelationId("CORR-EC1-16")[0].succeeded(),
              "Q3/C1-26: EC1-16 DataInconsistency recorded in AuditLog");
    }
}

} // namespace

int main() {
    testValidFlows();
    testBoundaryCases();
    testViolationCases();

    if (g_failedChecks != 0) {
        std::cerr << "CustomerMenuTest failed with " << g_failedChecks << " error(s).\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
