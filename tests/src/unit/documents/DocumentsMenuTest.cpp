#include "presentation/documents/DocumentsMenu.h"

#include "domain/audit/AuditLog.h"
#include "domain/booking/Booking.h"
#include "domain/booking/CargoItem.h"
#include "domain/booking/Shipment.h"
#include "domain/booking/ShipmentStatus.h"
#include "domain/booking/SurchargeRecord.h"
#include "domain/booking/SurchargeType.h"
#include "domain/common/DateTime.h"
#include "domain/documents/AdjustmentNote.h"
#include "domain/documents/DebitNote.h"
#include "domain/documents/DebitNoteService.h"
#include "domain/documents/DemDetAlertService.h"
#include "domain/fees/DemDetTier.h"
#include "domain/fees/IFeeCalculator.h"
#include "domain/fees/Money.h"
#include "domain/fees/Tariff.h"
#include "domain/interfaces/IDataRepository.h"
#include "domain/transport/ShippingRoute.h"
#include "domain/undo/UndoService.h"
#include "fakes/FakeAuditLogger.h"
#include "fakes/FakeClock.h"

#include <cstdlib>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using logistics::AdjustmentNote;
using logistics::AuditLog;
using logistics::Booking;
using logistics::CargoItem;
using logistics::Container;
using logistics::Customer;
using logistics::CustomerOperation;
using logistics::DateTime;
using logistics::DebitNote;
using logistics::DebitNoteFeeItem;
using logistics::DebitNoteService;
using logistics::DebitNoteStatus;
using logistics::DemDetAlertService;
using logistics::DemDetTier;
using logistics::DocumentsMenu;
using logistics::FakeAuditLogger;
using logistics::FakeClock;
using logistics::FeeCalculationContext;
using logistics::FeeType;
using logistics::IDataRepository;
using logistics::IFeeCalculator;
using logistics::Money;
using logistics::Shipment;
using logistics::ShipmentStatus;
using logistics::ShippingLine;
using logistics::ShippingRoute;
using logistics::SurchargeRecord;
using logistics::SurchargeType;
using logistics::Tariff;
using logistics::UndoService;

static_assert(!std::is_copy_constructible_v<DocumentsMenu>,
              "DocumentsMenu must not be copy-constructible");
static_assert(!std::is_copy_assignable_v<DocumentsMenu>,
              "DocumentsMenu must not be copy-assignable");
static_assert(!std::is_move_constructible_v<DocumentsMenu>,
              "DocumentsMenu must not be move-constructible");
static_assert(!std::is_move_assignable_v<DocumentsMenu>,
              "DocumentsMenu must not be move-assignable");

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

class StubFeeCalculator final : public IFeeCalculator {
public:
    StubFeeCalculator(FeeType type, Money fixedFee)
        : type_(type), fixedFee_(fixedFee) {}

    FeeType getFeeType() const noexcept override { return type_; }

    Money calculate(const FeeCalculationContext&) const override {
        return fixedFee_;
    }

private:
    FeeType type_;
    Money fixedFee_;
};

class InMemoryMenuRepo final : public IDataRepository {
public:
    std::map<std::string, Booking> bookings;
    std::map<std::string, Shipment> shipments;
    std::map<std::string, ShippingRoute> routes;
    std::map<std::string, std::unique_ptr<DebitNote>> debitNotes;
    std::vector<Tariff> tariffs;
    bool inTx = false;

    void beginTransaction() override { inTx = true; }
    void commit() override { inTx = false; }
    void rollback() override { inTx = false; }
    bool isInTransaction() const noexcept override { return inTx; }

    Customer* findCustomerById(const std::string&) override { return nullptr; }
    const Customer* findCustomerById(const std::string&) const override { return nullptr; }
    bool existsCustomer(const std::string&) const override { return false; }
    std::vector<const Customer*> getAllCustomers() const override { return {}; }
    void saveCustomer(const Customer&) override {}

    Booking* findBookingById(const std::string& id) override {
        auto it = bookings.find(id);
        return (it == bookings.end()) ? nullptr : &it->second;
    }
    const Booking* findBookingById(const std::string& id) const override {
        auto it = bookings.find(id);
        return (it == bookings.end()) ? nullptr : &it->second;
    }
    bool existsBooking(const std::string& id) const override { return bookings.count(id) > 0; }
    std::vector<const Booking*> getAllBookings() const override {
        std::vector<const Booking*> out;
        for (const auto& kv : bookings) out.push_back(&kv.second);
        return out;
    }
    void saveBooking(const Booking& booking) override {
        bookings.insert_or_assign(booking.getBookingId(), booking);
    }

    Shipment* findShipmentById(const std::string& id) override {
        auto it = shipments.find(id);
        return (it == shipments.end()) ? nullptr : &it->second;
    }
    const Shipment* findShipmentById(const std::string& id) const override {
        auto it = shipments.find(id);
        return (it == shipments.end()) ? nullptr : &it->second;
    }
    bool existsShipment(const std::string& id) const override { return shipments.count(id) > 0; }
    std::vector<const Shipment*> getAllShipments() const override {
        std::vector<const Shipment*> out;
        for (const auto& kv : shipments) out.push_back(&kv.second);
        return out;
    }
    void saveShipment(const Shipment& shipment) override {
        shipments.insert_or_assign(shipment.getShipmentId(), shipment);
    }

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

    ShippingLine* findShippingLineById(const std::string&) override { return nullptr; }
    const ShippingLine* findShippingLineById(const std::string&) const override { return nullptr; }
    bool existsShippingLine(const std::string&) const override { return false; }
    std::vector<const ShippingLine*> getAllShippingLines() const override { return {}; }
    void saveShippingLine(const ShippingLine&) override {}

    ShippingRoute* findShippingRouteById(const std::string& id) override {
        auto it = routes.find(id);
        return (it == routes.end()) ? nullptr : &it->second;
    }
    const ShippingRoute* findShippingRouteById(const std::string& id) const override {
        auto it = routes.find(id);
        return (it == routes.end()) ? nullptr : &it->second;
    }
    bool existsShippingRoute(const std::string& id) const override { return routes.count(id) > 0; }
    std::vector<const ShippingRoute*> getAllShippingRoutes() const override {
        std::vector<const ShippingRoute*> out;
        for (const auto& kv : routes) out.push_back(&kv.second);
        return out;
    }
    void saveShippingRoute(const ShippingRoute& route) override {
        routes.insert_or_assign(route.getShippingRouteId(), route);
    }

    Tariff* findTariffById(const std::string&) override { return nullptr; }
    const Tariff* findTariffById(const std::string&) const override { return nullptr; }
    bool existsTariff(const std::string&) const override { return false; }
    std::vector<const Tariff*> getAllTariffs() const override {
        std::vector<const Tariff*> out;
        for (const auto& t : tariffs) out.push_back(&t);
        return out;
    }
    void saveTariff(const Tariff& tariff) override { tariffs.push_back(tariff); }
};

void seedSampleData(InMemoryMenuRepo& repo) {
    // Tuyến và biểu phí chuẩn cho LINE-1 / ROUTE-1
    repo.saveShippingRoute(ShippingRoute("ROUTE-1", "HCM - SGP", 1200, {"LINE-1"}));
    repo.saveTariff(Tariff(
        "LINE-1",
        "ROUTE-1",
        DateTime(2026, 1, 1, 0, 0, 0),
        DateTime(2027, 1, 1, 0, 0, 0),
        Money(1000),
        5,
        7,
        {DemDetTier(1, std::nullopt, Money(50000))},
        {DemDetTier(1, std::nullopt, Money(60000))},
        {},
        {}));

    // Lô 1: Completed -> dùng cho luồng DebitNote (NVCT)
    {
        const DateTime createdAt(2026, 12, 1, 8, 0, 0);
        const DateTime cutOff(2026, 12, 3, 17, 0, 0);
        const DateTime departedAt(2026, 12, 4, 8, 0, 0);
        const DateTime arrivedAt(2026, 12, 10, 8, 0, 0);
        const DateTime completedAt(2026, 12, 16, 10, 0, 0);

        Booking booking("SH-DONE", "CUST-01", "LINE-1", "ROUTE-1", createdAt, cutOff,
                        {CargoItem("Coffee", Money(500000))});
        Shipment shipment("SH-DONE", "LINE-1", "ROUTE-1", createdAt);
        shipment.assignContainer("CONT-01");
        shipment.advanceStatus(ShipmentStatus::InTransit, departedAt);
        shipment.advanceStatus(ShipmentStatus::ArrivedAtPort, arrivedAt);
        shipment.addSurcharge(SurchargeRecord(SurchargeType::THC, Money(150000), arrivedAt));
        shipment.advanceStatus(ShipmentStatus::Completed, completedAt);

        repo.saveBooking(booking);
        repo.saveShipment(shipment);
    }

    // Lô 2: ArrivedAtPort quá hạn DEM -> dùng cho cảnh báo YC4 (NVDH)
    {
        const DateTime arrivedAt(2026, 12, 10, 10, 0, 0);
        Booking booking("SH-ARR-OVR", "CUST-02", "LINE-1", "ROUTE-1",
                        arrivedAt.addDays(-5), arrivedAt.addDays(-3),
                        {CargoItem("Tea", Money(300000))});
        Shipment shipment("SH-ARR-OVR", "LINE-1", "ROUTE-1", arrivedAt.addDays(-5));
        shipment.assignContainer("CONT-02");
        shipment.advanceStatus(ShipmentStatus::InTransit, arrivedAt.addDays(-2));
        shipment.advanceStatus(ShipmentStatus::ArrivedAtPort, arrivedAt);

        repo.saveBooking(booking);
        repo.saveShipment(shipment);
    }

    // Lô 3: ArrivedAtPort thiếu biểu phí -> kiểm tra mục MissingTariffAlertItem
    {
        const DateTime arrivedAt(2026, 12, 14, 10, 0, 0);
        Booking booking("SH-ARR-NOTARIFF", "CUST-03", "LINE-X", "ROUTE-X",
                        arrivedAt.addDays(-5), arrivedAt.addDays(-3),
                        {CargoItem("Pepper", Money(200000))});
        Shipment shipment("SH-ARR-NOTARIFF", "LINE-X", "ROUTE-X", arrivedAt.addDays(-5));
        shipment.assignContainer("CONT-03");
        shipment.advanceStatus(ShipmentStatus::InTransit, arrivedAt.addDays(-2));
        shipment.advanceStatus(ShipmentStatus::ArrivedAtPort, arrivedAt);

        repo.saveBooking(booking);
        repo.saveShipment(shipment);
    }
}

void testNvdhDemDetScanAndRoleForwarding() {
    InMemoryMenuRepo repo;
    seedSampleData(repo);

    FakeClock clock(DateTime(2026, 12, 18, 10, 0, 0));
    FakeAuditLogger auditLogger;
    AuditLog auditLog(clock, auditLogger);
    UndoService undoService(repo, auditLog);
    StubFeeCalculator freightCalc(FeeType::Freight, Money(1000000));
    StubFeeCalculator demCalc(FeeType::DEM, Money(200000));
    StubFeeCalculator detCalc(FeeType::DET, Money(100000));

    DebitNoteService dnService(repo, clock, auditLog, undoService, freightCalc, demCalc, detCalc);
    DemDetAlertService alertService(repo, clock);
    DocumentsMenu menu(dnService, alertService);

    // Kịch bản NVDH:
    // - Chọn 1, nhấn Enter (dùng ngưỡng mặc định 3 ngày) -> thấy SH-ARR-OVR và SH-ARR-NOTARIFF
    // - Chọn 1, nhập "abc" -> báo lỗi định dạng số nguyên ở tầng Presentation
    // - Chọn 1, nhập "0" -> truyền xuống Domain Core -> BI TU CHOI
    // - Chọn 2 (cố tạo DebitNote bằng vai trò NVDH) -> truyền xuống Domain Core -> bị từ chối & ghi Audit
    // - Chọn 9 (lựa chọn sai) -> báo lỗi
    // - Chọn 0 -> thoát
    std::istringstream input(
        "1\n\n"
        "1\nabc\n"
        "1\n0\n"
        "2\nDN-DENIED\nSH-DONE\nCORR-NVDH-1\n"
        "5\nDN-DENIED\n"
        "6\nSH-DONE\n"
        "9\n"
        "0\n");
    std::ostringstream output;

    menu.run("NVDH", input, output);
    const std::string out = output.str();

    check(contains(out, "Ket qua          : THANH CONG"), "NVDH scan succeeds with default threshold");
    check(contains(out, "SH-ARR-OVR"), "Overdue shipment displayed in report");
    check(contains(out, "SH-ARR-NOTARIFF"), "Missing tariff shipment displayed in report");
    check(contains(out, "[LOI] Nguong canh bao phai la so nguyen hop le."),
          "Non-numeric threshold rejected at input layer");
    check(contains(out, "Ket qua          : BI TU CHOI"),
          "Zero threshold rejected by Domain Core");
    check(contains(out, "Only NVCT is authorized to create a draft DebitNote."),
          "NVDH role forwarded to DebitNoteService without UI bypass");
    check(contains(out, "[TU CHOI] Only NVCT is authorized to look up DebitNotes."),
          "NVDH lookup attempts rejected via DebitNoteService");
    check(auditLogger.entryCount() == 3,
          "Denied DebitNote create and lookup attempts by NVDH recorded in AuditLog");
    check(contains(out, "[LOI] Lua chon khong hop le: 9"),
          "Invalid menu choice reported");
    check(contains(out, "Da thoat menu chung tu."), "Menu exits cleanly on 0");
}

void testNvctFullDebitNoteFlowAndLookup() {
    InMemoryMenuRepo repo;
    seedSampleData(repo);

    FakeClock clock(DateTime(2026, 12, 18, 10, 0, 0));
    FakeAuditLogger auditLogger;
    AuditLog auditLog(clock, auditLogger);
    UndoService undoService(repo, auditLog);
    StubFeeCalculator freightCalc(FeeType::Freight, Money(1000000));
    StubFeeCalculator demCalc(FeeType::DEM, Money(200000));
    StubFeeCalculator detCalc(FeeType::DET, Money(100000));

    DebitNoteService dnService(repo, clock, auditLog, undoService, freightCalc, demCalc, detCalc);
    DemDetAlertService alertService(repo, clock);
    DocumentsMenu menu(dnService, alertService);

    // Kịch bản NVCT:
    // - Chọn 1 (gọi YC4 bằng vai trò NVCT) -> truyền xuống Domain Core -> BI TU CHOI
    // - Chọn 2: lập DN-DRAFT-1 cho SH-DONE (để trống correlationId để tự động sinh)
    // - Chọn 3: nhập sai số tiền "not_a_number" -> báo lỗi nhập liệu
    // - Chọn 3: thêm ADJ-1 giảm 50000 vào DEM (có correlationId tường minh)
    // - Chọn 5: tra cứu DN-DRAFT-1 -> hiển thị tổng gốc 1450000, tổng điều chỉnh 1400000
    // - Chọn 4: phát hành DN-DRAFT-1 -> DN-ISSUED-1
    // - Chọn 6: tra cứu theo SH-DONE -> thấy DN-ISSUED-1 ở trạng thái ISSUED, nguồn DN-DRAFT-1
    // - Chọn 5: tra cứu mã không tồn tại -> thông báo không tìm thấy
    // - Kết thúc bằng EOF (không nhập 0) -> thoát an toàn
    std::istringstream input(
        "1\n3\n"
        "2\nDN-DRAFT-1\nSH-DONE\n\n"
        "3\nDN-DRAFT-1\nADJ-BAD\nDEM\nnot_a_number\n"
        "3\nDN-DRAFT-1\nADJ-1\nDEM\n-50000\nGiam phi thoa thuan\nCORR-ADJ-1\n"
        "5\nDN-DRAFT-1\n"
        "4\nDN-DRAFT-1\nDN-ISSUED-1\n\n"
        "6\nSH-DONE\n"
        "5\nDN-KHONG-TON-TAI\n");
    std::ostringstream output;

    menu.run("NVCT", input, output);
    const std::string out = output.str();

    check(contains(out, "Only NVDH is authorized to scan DEM/DET alerts."),
          "NVCT rejected by DemDetAlertService");
    check(contains(out, "Draft DebitNote created."),
          "NVCT creates draft DebitNote with auto-generated correlationId");
    check(contains(out, "[LOI] So tien dieu chinh phai la so nguyen 64-bit hop le."),
          "Non-numeric adjustment amount caught at input layer");
    check(contains(out, "AdjustmentNote added to draft DebitNote."),
          "NVCT adds AdjustmentNote successfully");
    check(contains(out, "Tong goc         : 1950000 VND"),
          "Lookup displays initial total (500,000 + 1,000,000 + 200,000 + 100,000 + 150,000)");
    check(contains(out, "Tong sau dieu ch : 1900000 VND"),
          "Lookup displays adjusted total after -50,000");
    check(contains(out, "DebitNote issued successfully."),
          "NVCT issues immutable DebitNote");
    check(contains(out, "Ma chung tu      : DN-ISSUED-1"),
          "Shipment lookup displays issued DebitNote");
    check(contains(out, "Nguon ban nhap   : DN-DRAFT-1"),
          "Issued DebitNote displays sourceDraftId");
    check(contains(out, "Khong tim thay Debit Note voi ma: DN-KHONG-TON-TAI"),
          "Lookup missing DebitNote handled gracefully");
    check(contains(out, "Ket thuc nhap lieu. Thoat menu chung tu."),
          "EOF exits menu loop cleanly");
    check(auditLogger.entryCount() == 3,
          "Create draft, add adjustment, and issue all recorded in AuditLog");
}

} // namespace

int main() {
    testNvdhDemDetScanAndRoleForwarding();
    testNvctFullDebitNoteFlowAndLookup();

    if (g_failedChecks != 0) {
        std::cerr << "DocumentsMenuTest failed with " << g_failedChecks << " error(s).\n";
        return EXIT_FAILURE;
    }
    std::cout << "DocumentsMenuTest passed.\n";
    return EXIT_SUCCESS;
}
