#include "domain/audit/AuditLog.h"
#include "domain/booking/Booking.h"
#include "domain/booking/BookingShipmentService.h"
#include "domain/booking/CargoItem.h"
#include "domain/booking/Shipment.h"
#include "domain/common/DateTime.h"
#include "domain/common/Role.h"
#include "domain/customer/Customer.h"
#include "domain/customer/CustomerOperation.h"
#include "domain/customer/CustomerOperationService.h"
#include "domain/documents/DebitNote.h"
#include "domain/fees/DemDetTier.h"
#include "domain/fees/Money.h"
#include "domain/fees/Tariff.h"
#include "domain/interfaces/IClock.h"
#include "domain/interfaces/IDataRepository.h"
#include "domain/transport/Container.h"
#include "domain/transport/ShippingLine.h"
#include "domain/transport/ShippingRoute.h"
#include "domain/undo/UndoService.h"
#include "fakes/FakeAuditLogger.h"
#include "fakes/FakeClock.h"
#include "presentation/booking/BookingMenu.h"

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
using logistics::BookingMenu;
using logistics::BookingShipmentService;
using logistics::BookingStatus;
using logistics::CancellationRate;
using logistics::CargoItem;
using logistics::Container;
using logistics::ContainerStatus;
using logistics::Customer;
using logistics::CustomerOperation;
using logistics::CustomerOperationService;
using logistics::CustomerOperationStatus;
using logistics::DateTime;
using logistics::DebitNote;
using logistics::DemDetTier;
using logistics::FakeAuditLogger;
using logistics::FakeClock;
using logistics::IClock;
using logistics::IDataRepository;
using logistics::Money;
using logistics::Role;
using logistics::Shipment;
using logistics::ShipmentStatus;
using logistics::ShippingLine;
using logistics::ShippingRoute;
using logistics::SurchargeType;
using logistics::Tariff;
using logistics::UndoService;

// Kiểm chứng compile-time: cấm Copy/Move và cưỡng chế ranh giới 3 tầng.
static_assert(!std::is_copy_constructible_v<BookingMenu>, "BookingMenu must not be copyable");
static_assert(!std::is_copy_assignable_v<BookingMenu>, "BookingMenu must not be copy-assignable");
static_assert(!std::is_move_constructible_v<BookingMenu>, "BookingMenu must not be movable");
static_assert(!std::is_move_assignable_v<BookingMenu>, "BookingMenu must not be move-assignable");
static_assert(std::is_constructible_v<BookingMenu, BookingShipmentService&>,
              "BookingMenu must accept BookingShipmentService&");
static_assert(!std::is_constructible_v<BookingMenu, IDataRepository&>,
              "BookingMenu must not accept IDataRepository");
static_assert(!std::is_constructible_v<BookingMenu, CustomerOperationService&>,
              "BookingMenu must not accept CustomerOperationService");
static_assert(!std::is_constructible_v<BookingMenu, UndoService&>,
              "BookingMenu must not accept UndoService");
static_assert(!std::is_constructible_v<BookingMenu, const IClock&>,
              "BookingMenu must not accept IClock");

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

// Repository cục bộ phục vụ test cô lập BookingMenu (không phụ thuộc Tariff.cpp / File I/O).
class MenuBookingRepo final : public IDataRepository {
public:
    void beginTransaction() override {
        if (inTx_) {
            throw std::logic_error("Transaction already active");
        }
        snapBookings_ = bookings_;
        snapShipments_ = shipments_;
        snapOperations_ = operations_;
        snapContainers_ = containers_;
        inTx_ = true;
    }
    void commit() override {
        if (!inTx_) {
            throw std::logic_error("No active transaction");
        }
        snapBookings_.clear();
        snapShipments_.clear();
        snapOperations_.clear();
        snapContainers_.clear();
        inTx_ = false;
    }
    void rollback() override {
        if (inTx_) {
            bookings_ = snapBookings_;
            shipments_ = snapShipments_;
            operations_ = snapOperations_;
            containers_ = snapContainers_;
            snapBookings_.clear();
            snapShipments_.clear();
            snapOperations_.clear();
            snapContainers_.clear();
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

    Container* findContainerById(const std::string& id) override {
        auto it = containers_.find(id);
        return it != containers_.end() ? &it->second : nullptr;
    }
    const Container* findContainerById(const std::string& id) const override {
        auto it = containers_.find(id);
        return it != containers_.end() ? &it->second : nullptr;
    }
    bool existsContainer(const std::string& id) const override {
        return containers_.find(id) != containers_.end();
    }
    std::vector<const Container*> getAllContainers() const override {
        std::vector<const Container*> out;
        for (const auto& kv : containers_) {
            out.push_back(&kv.second);
        }
        return out;
    }
    void saveContainer(const Container& c) override {
        containers_.insert_or_assign(c.getContainerId(), c);
    }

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

    ShippingLine* findShippingLineById(const std::string& id) override {
        auto it = lines_.find(id);
        return it != lines_.end() ? &it->second : nullptr;
    }
    const ShippingLine* findShippingLineById(const std::string& id) const override {
        auto it = lines_.find(id);
        return it != lines_.end() ? &it->second : nullptr;
    }
    bool existsShippingLine(const std::string& id) const override {
        return lines_.find(id) != lines_.end();
    }
    std::vector<const ShippingLine*> getAllShippingLines() const override {
        std::vector<const ShippingLine*> out;
        for (const auto& kv : lines_) {
            out.push_back(&kv.second);
        }
        return out;
    }
    void saveShippingLine(const ShippingLine& line) override {
        lines_.insert_or_assign(line.getShippingLineId(), line);
    }

    ShippingRoute* findShippingRouteById(const std::string& id) override {
        auto it = routes_.find(id);
        return it != routes_.end() ? &it->second : nullptr;
    }
    const ShippingRoute* findShippingRouteById(const std::string& id) const override {
        auto it = routes_.find(id);
        return it != routes_.end() ? &it->second : nullptr;
    }
    bool existsShippingRoute(const std::string& id) const override {
        return routes_.find(id) != routes_.end();
    }
    std::vector<const ShippingRoute*> getAllShippingRoutes() const override {
        std::vector<const ShippingRoute*> out;
        for (const auto& kv : routes_) {
            out.push_back(&kv.second);
        }
        return out;
    }
    void saveShippingRoute(const ShippingRoute& route) override {
        routes_.insert_or_assign(route.getShippingRouteId(), route);
    }

    void clearTariffs() { tariffs_.clear(); }

    logistics::Tariff* findTariffById(const std::string&) override { return nullptr; }
    const logistics::Tariff* findTariffById(const std::string&) const override { return nullptr; }
    bool existsTariff(const std::string&) const override { return false; }
    std::vector<const logistics::Tariff*> getAllTariffs() const override {
        std::vector<const logistics::Tariff*> out;
        out.reserve(tariffs_.size());
        for (const auto& t : tariffs_) {
            out.push_back(&t);
        }
        return out;
    }
    void saveTariff(const logistics::Tariff& tariff) override { tariffs_.push_back(tariff); }

private:
    bool inTx_ = false;
    std::unordered_map<std::string, Customer> customers_;
    std::unordered_map<std::string, Booking> bookings_;
    std::unordered_map<std::string, Shipment> shipments_;
    std::unordered_map<std::string, CustomerOperation> operations_;
    std::unordered_map<std::string, Container> containers_;
    std::unordered_map<std::string, ShippingLine> lines_;
    std::unordered_map<std::string, ShippingRoute> routes_;
    std::unordered_map<std::string, std::unique_ptr<DebitNote>> debitNotes_;
    std::vector<Tariff> tariffs_;

    std::unordered_map<std::string, Booking> snapBookings_;
    std::unordered_map<std::string, Shipment> snapShipments_;
    std::unordered_map<std::string, CustomerOperation> snapOperations_;
    std::unordered_map<std::string, Container> snapContainers_;
};

void seedCatalog(MenuBookingRepo& repo) {
    repo.saveCustomer(Customer("KH-01", "Cong ty XNK A", "0901234567"));
    repo.saveShippingLine(ShippingLine("LINE-1", "Maersk", {"ROUTE-1"}));
    repo.saveShippingRoute(ShippingRoute("ROUTE-1", "HCM-SGP", 1100, {"LINE-1"}));
    repo.saveContainer(Container("CONT-01", ContainerStatus::Available));
    repo.saveTariff(Tariff(
        "LINE-1",
        "ROUTE-1",
        DateTime(2026, 1, 1, 0, 0, 0),
        DateTime(2027, 1, 1, 0, 0, 0),
        Money(12000000),
        3,
        3,
        std::vector<DemDetTier>{},
        std::vector<DemDetTier>{},
        std::map<SurchargeType, Money>{
            {SurchargeType::THC, Money(300000)},
            {SurchargeType::SealFee, Money(50000)},
            {SurchargeType::BillOfLadingFee, Money(100000)}
        },
        std::vector<CancellationRate>{
            CancellationRate{0, Money(1000000)},
            CancellationRate{24, Money(500000)}
        }));
}

// Nhóm 1: Luồng nghiệp vụ hợp lệ đầy đủ (tạo -> gắn container -> phụ phí tự tra Tariff -> tiến trạng thái -> hủy tự tra Tariff -> tra cứu/liệt kê)
void testValidFlows() {
    MenuBookingRepo repo;
    seedCatalog(repo);

    FakeClock clock(DateTime(2026, 12, 20, 8, 0, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    CustomerOperationService opService(repo, auditLog);
    UndoService undoService(repo, auditLog);
    BookingShipmentService service(repo, clock, auditLog, &opService, &undoService);
    BookingMenu menu(service);

    // NVDH thực hiện vòng đời hoàn chỉnh BKG-0001 (tạo 2 dòng hàng trùng tên, gắn CONT-01, ghi 2 phụ phí tự tra Tariff, lên Completed)
    // và tạo + gắn + hủy BKG-0002 (phí hủy tự tra Tariff, không nhập tay tiền; nhấn Enter lấy correlationId tự động duy nhất).
    std::istringstream nvdhIn(
        "1\nKH-01\nLINE-1\nROUTE-1\n2026-12-25 12:00:00\n2\nGao ST25\n100000\nGao ST25\n100000\n\n"
        "2\nBKG-0001\nCONT-01\nCORR-ASSIGN-1\n"
        "5\nBKG-0001\nTHC\nPhi xep do\nCORR-SUR-1\n"
        "5\nBKG-0001\nSealFee\n\nCORR-SUR-2\n"
        "3\nBKG-0001\n1\nCORR-ADV-1\n"
        "3\nBKG-0001\n2\nCORR-ADV-2\n"
        "3\nBKG-0001\n3\nCORR-ADV-3\n"
        "1\nKH-01\nLINE-1\nROUTE-1\n2026-12-26\n1\nCa phe\n250000\n\n"
        "2\nBKG-0002\nCONT-01\nCORR-ASSIGN-2\n"
        "4\nBKG-0002\nCORR-CANCEL-2\n"
        "0\n");
    std::ostringstream nvdhOut;
    menu.run("NVDH", nvdhIn, nvdhOut);

    const std::string nvdhText = nvdhOut.str();
    check(contains(nvdhText, "TotalCargo=200000"), "valid: duplicate CargoItem total summed (C-23)");
    check(contains(nvdhText, "THC | Amount=300000"), "valid: THC surcharge auto-resolved from Tariff (C-24)");
    check(contains(nvdhText, "SealFee | Amount=50000"), "valid: SealFee surcharge auto-resolved from Tariff (C-24)");
    check(contains(nvdhText, "Status=Completed"), "valid: BKG-0001 completed");
    check(contains(nvdhText, "Status=Cancelled"), "valid: BKG-0002 cancelled");
    check(contains(nvdhText, "CancellationFee=500000"), "valid: cancellationFee auto-resolved from Tariff (C-25)");
    check(contains(nvdhText, "[THONG BAO NVCT]"), "valid: NVCT notification displayed on Completed & Cancelled (Output-6)");

    // P2-5: 2 lượt tạo nhấn Enter sinh 2 correlationId mặc định khác nhau.
    const auto allLogs = logger.readAll();
    check(!allLogs.empty() && allLogs[0].correlationId().find("CREATE_BOOKING_SHIPMENT-") == 0,
          "P2-5: default correlationId has auto-increment suffix");
    std::string secondCreateCorr;
    for (std::size_t i = 1; i < allLogs.size(); ++i) {
        if (allLogs[i].correlationId().find("CREATE_BOOKING_SHIPMENT-") == 0) {
            secondCreateCorr = allLogs[i].correlationId();
            break;
        }
    }
    check(!secondCreateCorr.empty() && secondCreateCorr != allLogs[0].correlationId(),
          "P2-5: two default CREATE_BOOKING_SHIPMENT correlationIds must be distinct");

    const Shipment* s1 = repo.findShipmentById("BKG-0001");
    check(s1 != nullptr && s1->getStatus() == ShipmentStatus::Completed &&
              !s1->getContainerId().has_value(),
          "valid: BKG-0001 Completed and container detached (C-19)");

    const Booking* b2 = repo.findBookingById("BKG-0002");
    const Shipment* s2 = repo.findShipmentById("BKG-0002");
    const CustomerOperation* op2 = repo.findCustomerOperationById("BKG-0002");
    check(b2 != nullptr && b2->getStatus() == BookingStatus::Cancelled, "valid: BKG-0002 Booking Cancelled");
    check(s2 != nullptr && s2->getStatus() == ShipmentStatus::Cancelled &&
              !s2->getContainerId().has_value(),
          "valid: BKG-0002 Shipment Cancelled and container detached");
    check(op2 != nullptr && op2->getStatus() == CustomerOperationStatus::CancelledPendingDebitNote,
          "valid: BKG-0002 CustomerOperation synced to CancelledPendingDebitNote");
    check(repo.findContainerById("CONT-01")->isAvailable(),
          "valid: CONT-01 returned to Available after release");
    check(undoService.pendingCount(Role::NVDH) == 4,
          "valid: UndoService recorded 2 assign + 2 surcharge commands");

    // NVCT chỉ đọc: tra cứu (6), liệt kê Booking (7), liệt kê Shipment (8), liệt kê Container (9).
    std::istringstream nvctIn(
        "6\nBKG-0001\n\n"
        "7\n\n"
        "8\n\n"
        "9\n\n"
        "0\n");
    std::ostringstream nvctOut;
    menu.run("NVCT", nvctIn, nvctOut);

    const std::string nvctText = nvctOut.str();
    check(contains(nvctText, "Danh sach Booking (2 ban ghi)"), "valid: NVCT lists 2 bookings");
    check(contains(nvctText, "Danh sach Shipment (2 ban ghi)"), "valid: NVCT lists 2 shipments");
    check(contains(nvctText, "Danh sach Container (1 ban ghi)"), "valid: NVCT lists 1 container (Output-2)");
    check(contains(nvctText, "[Container] ID=CONT-01 | Status=Available"), "valid: CONT-01 displayed");
    check(contains(nvctText, "[Shipment] ID=BKG-0001"), "valid: NVCT finds BKG-0001");
}

// Nhóm 2: Kịch bản biên (danh sách rỗng, dữ liệu thô chuyển xuống Domain Core ghi AuditLog, CRLF, EOF giữa chừng)
void testBoundaryCases() {
    MenuBookingRepo repo;
    seedCatalog(repo);

    FakeClock clock(DateTime(2026, 12, 20, 8, 0, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    BookingShipmentService service(repo, clock, auditLog);
    BookingMenu menu(service);

    std::istringstream in(
        "7\r\n\r\n"
        "8\r\n\r\n"
        "6\r\nBKG-404\r\n\r\n"
        "1\r\nKH-01\r\nLINE-1\r\nROUTE-1\r\n2026-02-30 10:00:00\r\n1\r\nHang\r\n1000\r\nCORR-BAD-DATE\r\n"
        "1\r\nKH-01\r\nLINE-1\r\nROUTE-1\r\n2026-12-25 10:00:00\r\n0\r\nCORR-ZERO-ITEMS\r\n"
        "1\r\nKH-01\r\nLINE-1\r\nROUTE-1\r\n2026-12-25 10:00:00\r\n999999999999999\r\n"
        "1\r\nKH-01\r\nLINE-1\r\nROUTE-1\r\n2026-12-25 10:00:00\r\n1\r\nHang\r\n12abc\r\nCORR-BAD-AMT1\r\n"
        "1\r\nKH-01\r\nLINE-1\r\nROUTE-1\r\n2026-12-25 10:00:00\r\n1\r\nHang\r\n9223372036854775808\r\nCORR-BAD-AMT2\r\n"
        "1\r\nKH-01\r\nLINE-1\r\nROUTE-1\r\n2026-12-25 10:00:00\r\n1\r\nHang\r\n0\r\nCORR-ZERO-AMT\r\n"
        "1\r\nKH-01\r\nLINE-1\r\nROUTE-1\r\n2026-12-25 10:00:00\r\n1\r\nHang\r\n-500\r\nCORR-NEG-AMT\r\n"
        "3\r\nBKG-0001\r\n99\r\nCORR-BAD-STAT\r\n"
        "88\r\n"
        "0\r\n");
    std::ostringstream out;
    menu.run("NVDH", in, out);

    const std::string text = out.str();
    check(contains(text, "Khong co Booking nao."), "boundary: empty bookings list message");
    check(contains(text, "Khong co Shipment nao."), "boundary: empty shipments list message");
    check(contains(text, "BI TU CHOI [BookingOrShipmentNotFound]"), "boundary: not found lookup");
    check(contains(text, "BI TU CHOI [InvalidInput]"),
          "P1-2: invalid cutOff, cargo items, and status rejected by Domain Core");
    check(contains(text, "So luong dong hang hoa vuot qua gioi han cho phep"),
          "boundary: huge itemCount 999999999999999 rejected safely without bad_alloc");
    check(contains(text, "Lua chon khong hop le."), "boundary: invalid menu choice handled");

    // P1-2 / C-43: các lỗi nhập liệu nghiệp vụ (cutOff sai, 0 dòng hàng, giá 0/-500/không hợp lệ, trạng thái 99) đều có AuditLog!
    check(auditLog.findByCorrelationId("CORR-BAD-DATE").size() == 1,
          "P1-2/EC-1: invalid cutOff recorded in AuditLog");
    check(auditLog.findByCorrelationId("CORR-ZERO-ITEMS").size() == 1,
          "P1-2/EC-1: zero cargo items recorded in AuditLog");
    check(auditLog.findByCorrelationId("CORR-BAD-AMT1").size() == 1 &&
              auditLog.findByCorrelationId("CORR-BAD-AMT2").size() == 1 &&
              auditLog.findByCorrelationId("CORR-ZERO-AMT").size() == 1 &&
              auditLog.findByCorrelationId("CORR-NEG-AMT").size() == 1,
          "P1-2/EC-8: invalid/zero/negative cargo amounts recorded in AuditLog");
    check(auditLog.findByCorrelationId("CORR-BAD-STAT").size() == 1,
          "P1-2/EC-2: invalid target status '99' recorded in AuditLog");

    // Tiếng Việt UTF-8 kèm CRLF ở tên hàng hóa và mô tả phụ phí; đồng thời kiểm chứng P3-03 trim choice & correlationId.
    {
        std::istringstream utf8CrlfIn(
            "  1 \r\nKH-01\r\nLINE-1\r\nROUTE-1\r\n2026-12-25 10:00:00\r\n1\r\n"
            "Gạo ST25 xuất khẩu\r\n250000\r\n  CORR-UTF8-1  \r\n"
            "\t5\t\r\nBKG-0001\r\nTHC\r\nPhí xếp dỡ cảng Cát Lái\r\n CORR-UTF8-2 \r\n"
            "  0  \r\n");
        std::ostringstream utf8CrlfOut;
        menu.run("NVDH", utf8CrlfIn, utf8CrlfOut);
        const Booking* bUtf8 = repo.findBookingById("BKG-0001");
        const Shipment* sUtf8 = repo.findShipmentById("BKG-0001");
        check(bUtf8 != nullptr && bUtf8->getCargoItems().size() == 1 &&
                  bUtf8->getCargoItems()[0].getProductName() == "Gạo ST25 xuất khẩu",
              "boundary: UTF-8 Vietnamese cargo name preserved with CRLF and trimmed choice");
        check(sUtf8 != nullptr && sUtf8->getSurcharges().size() == 1 &&
                  sUtf8->getSurcharges()[0].getAmount() == Money(300000) &&
                  sUtf8->getSurcharges()[0].getDescription() ==
                      std::optional<std::string>("Phí xếp dỡ cảng Cát Lái"),
              "boundary: UTF-8 Vietnamese surcharge description preserved with auto-resolved Tariff amount");
        check(auditLog.findByCorrelationId("CORR-UTF8-1").size() == 1 &&
                  auditLog.findByCorrelationId("CORR-UTF8-2").size() == 1,
              "P3-03: trimmed choice and correlationId recorded cleanly in AuditLog");
    }

    // EOF ngay đầu và giữa các luồng phụ (assign, advance, cancel, surcharge, create).
    {
        std::istringstream eofIn("");
        std::ostringstream eofOut;
        menu.run("NVDH", eofIn, eofOut);
        check(contains(eofOut.str(), "DIEU PHOI BOOKING & SHIPMENT"), "boundary: EOF exits cleanly");
    }
    {
        std::istringstream eofMid("1\nKH-01\nLINE-1\nROUTE-1\n2026-12-25\n2\nHang 1\n1000\n");
        std::ostringstream eofMidOut;
        menu.run("NVDH", eofMid, eofMidOut);
        check(contains(eofMidOut.str(), "Da huy thao tac"), "boundary: EOF mid-cargo cancels safely");
    }
    {
        std::istringstream eofAssign("2\nBKG-0001\n");
        std::ostringstream eofAssignOut;
        menu.run("NVDH", eofAssign, eofAssignOut);
        check(contains(eofAssignOut.str(), "Da huy thao tac"),
              "boundary: EOF mid-assign cancels safely");
    }
    {
        std::istringstream eofAdv("3\nBKG-0001\n1\n");
        std::ostringstream eofAdvOut;
        menu.run("NVDH", eofAdv, eofAdvOut);
        check(contains(eofAdvOut.str(), "Da huy thao tac"),
              "boundary: EOF at advance correlationId cancels safely");
    }
    {
        std::istringstream eofCancel("4\nBKG-0001\n");
        std::ostringstream eofCancelOut;
        menu.run("NVDH", eofCancel, eofCancelOut);
        check(contains(eofCancelOut.str(), "Da huy thao tac"),
              "boundary: EOF mid-cancel cancels safely");
    }
    {
        std::istringstream eofSur("5\nBKG-0001\nTHC\n");
        std::ostringstream eofSurOut;
        menu.run("NVDH", eofSur, eofSurOut);
        check(contains(eofSurOut.str(), "Da huy thao tac"),
              "boundary: EOF mid-surcharge cancels safely");
    }
}

// Nhóm 3: Cố tình vi phạm (phân quyền NVCT/ADMIN/"" bảo toàn rawRoleCode, SSOT phụ phí, thiếu Tariff, hết Container)
void testViolationCases() {
    MenuBookingRepo repo;
    seedCatalog(repo);

    FakeClock clock(DateTime(2026, 12, 20, 8, 0, 0));
    FakeAuditLogger logger;
    AuditLog auditLog(clock, logger);
    BookingShipmentService service(repo, clock, auditLog);
    BookingMenu menu(service);

    // Tạo sẵn 1 Booking hợp lệ để test các vi phạm nghiệp vụ.
    const auto created = service.createBookingAndShipment(
        "NVDH", "KH-01", "LINE-1", "ROUTE-1",
        DateTime(2026, 12, 25, 12, 0, 0),
        {CargoItem("Rice", Money(100000))},
        "SEED-BKG");
    check(created.succeeded() && created.bookingId() == std::optional<std::string>("BKG-0001"),
          "violation setup: seeded BKG-0001");

    // P1-2 / EC-16: NVCT gửi dữ liệu sai ở tạo Booking (cutOff sai), chuyển trạng thái ("99"), phụ phí ("Other")
    // -> Domain Core kiểm tra quyền NVDH TRƯỚC -> Unauthorized + AuditLog!
    {
        std::istringstream in(
            "1\nKH-01\nLINE-1\nROUTE-1\nbad-date\n0\nCORR-NVCT-CREATE-RAW\n"
            "3\nBKG-0001\n99\nCORR-NVCT-ADV-RAW\n"
            "5\nBKG-0001\nOther\n\nCORR-NVCT-SUR\n"
            "0\n");
        std::ostringstream out;
        menu.run("NVCT", in, out);
        check(contains(out.str(), "BI TU CHOI [Unauthorized]"),
              "violation: NVCT raw inputs rejected as Unauthorized before input parsing");
        check(auditLog.findByCorrelationId("CORR-NVCT-CREATE-RAW").size() == 1 &&
                  auditLog.findByCorrelationId("CORR-NVCT-ADV-RAW").size() == 1 &&
                  auditLog.findByCorrelationId("CORR-NVCT-SUR").size() == 1,
              "violation: all 3 NVCT denials logged in AuditLog");
    }

    // Vai trò sai "ADMIN" và rỗng "" truyền nguyên vào Service và bảo toàn rawRoleCode (C-44).
    {
        std::istringstream in("2\nBKG-0001\nCONT-01\nCORR-ADMIN-ASSIGN\n0\n");
        std::ostringstream out;
        menu.run("ADMIN", in, out);
        check(contains(out.str(), "BI TU CHOI [Unauthorized]"), "violation: ADMIN assign rejected");
        const auto entries = auditLog.findByCorrelationId("CORR-ADMIN-ASSIGN");
        check(entries.size() == 1 && entries[0].roleCode() == "ADMIN",
              "violation: rawRoleCode ADMIN preserved in AuditLog");
    }
    {
        std::istringstream in("9\nCORR-EMPTY-LIST-CONT\n0\n");
        std::ostringstream out;
        menu.run("", in, out);
        check(contains(out.str(), "BI TU CHOI [Unauthorized]"),
              "violation: empty role listContainers rejected");
        const auto entries = auditLog.findByCorrelationId("CORR-EMPTY-LIST-CONT");
        check(entries.size() == 1 && entries[0].roleCode().empty(),
              "violation: empty rawRoleCode preserved in AuditLog");
    }

    // Kiểm tra hiển thị NoAvailableContainer (EC-7) và TariffNotFound qua BookingMenu.
    {
        repo.saveContainer(Container("CONT-01", ContainerStatus::OutOfService));
        repo.clearTariffs();
        std::istringstream in(
            "2\nBKG-0001\nCONT-01\nCORR-NO-CONT\n"
            "4\nBKG-0001\nCORR-NO-TARIFF-CANCEL\n"
            "5\nBKG-0001\nTHC\n\nCORR-NO-TARIFF-SUR\n"
            "0\n");
        std::ostringstream out;
        menu.run("NVDH", in, out);
        const std::string text = out.str();
        check(contains(text, "BI TU CHOI [NoAvailableContainer]"),
              "violation: EC-7 NoAvailableContainer displayed cleanly");
        check(contains(text, "BI TU CHOI [TariffNotFound]"),
              "violation: TariffNotFound displayed cleanly for cancel & surcharge");
        check(auditLog.findByCorrelationId("CORR-NO-CONT").size() == 1 &&
                  auditLog.findByCorrelationId("CORR-NO-TARIFF-CANCEL").size() == 1 &&
                  auditLog.findByCorrelationId("CORR-NO-TARIFF-SUR").size() == 1,
              "violation: NoAvailableContainer & TariffNotFound recorded in AuditLog");
        seedCatalog(repo);
    }

    // NVDH gửi mã phụ phí ngoài SSOT ("Other"), nhảy bước sang Completed, correlationId trắng.
    {
        std::istringstream in(
            "5\nBKG-0001\nOther\n\nCORR-BAD-SSOT\n"
            "3\nBKG-0001\nCompleted\nCORR-SKIP-STEP\n"
            "3\nBKG-0001\nCancelled\nCORR-ADV-CANCEL\n"
            "6\nBKG-0001\n   \n"
            "1\nKH-01\nLINE-1\nROUTE-1\n2026-12-25\n1\nHang\n1000\n   \t \n"
            "2\nBKG-0001\nCONT-01\n   \n"
            "3\nBKG-0001\n1\n   \n"
            "4\nBKG-0001\n   \n"
            "5\nBKG-0001\nTHC\n\n   \n"
            "0\n");
        std::ostringstream out;
        menu.run("NVDH", in, out);
        const std::string text = out.str();
        check(contains(text, "BI TU CHOI [InvalidInput]"),
              "violation: SSOT invalid surcharge rejected");
        check(contains(text, "BI TU CHOI [InvalidStateTransition]"),
              "violation: invalid state transition rejected");
        check(contains(text, "Loi tra cuu Booking & Shipment:"),
              "violation: blank correlationId caught safely on find");
        check(contains(text, "Loi tao Booking & Shipment:"),
              "violation: blank correlationId caught safely on create");
        check(contains(text, "Loi gan container:"),
              "violation: blank correlationId caught safely on assign");
        check(contains(text, "Loi chuyen trang thai Shipment:"),
              "violation: blank correlationId caught safely on advance");
        check(contains(text, "Loi huy Booking & Shipment:"),
              "violation: blank correlationId caught safely on cancel");
        check(contains(text, "Loi ghi nhan phu phi:"),
              "violation: blank correlationId caught safely on surcharge");
        check(auditLog.findByCorrelationId("CORR-BAD-SSOT").size() == 1,
              "violation: bad SSOT surcharge logged in AuditLog");
    }
}

} // namespace

int main() {
    testValidFlows();
    testBoundaryCases();
    testViolationCases();

    if (g_failedChecks != 0) {
        std::cerr << "BookingMenuTest failed with " << g_failedChecks << " error(s).\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
