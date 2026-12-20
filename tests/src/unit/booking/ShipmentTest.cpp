#include "domain/booking/Shipment.h"

#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace {

using logistics::DateTime;
using logistics::Money;
using logistics::Shipment;
using logistics::ShipmentStatus;
using logistics::SurchargeRecord;
using logistics::SurchargeType;
using logistics::kSurchargeTypes;

static_assert(kSurchargeTypes.size() >= 2,
              "ShipmentTest requires at least 2 entries in kSurchargeTypes");
static_assert(std::is_copy_constructible_v<Shipment>, "Shipment must be copy-constructible");
static_assert(std::is_copy_assignable_v<Shipment>, "Shipment must be copy-assignable");
static_assert(std::is_move_constructible_v<Shipment>, "Shipment must be move-constructible");
static_assert(std::is_move_assignable_v<Shipment>, "Shipment must be move-assignable");
static_assert(
    std::is_const_v<std::remove_reference_t<decltype(std::declval<const Shipment&>().getSurcharges())>>,
    "getSurcharges() must return const reference");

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

DateTime baseTime() {
    return DateTime(2026, 12, 19, 8, 0, 0);
}

Shipment makeSampleShipment(const std::string& id = "SHP-001") {
    return Shipment(id, "LINE-MAERSK", "ROUTE-HCM-SGP", baseTime());
}

void testConstructionAndIdentifierValidation() {
    const DateTime created = baseTime();
    Shipment shipment("  SHP-100 \t", "\nLINE-ONE ", " ROUTE-01  ", created);

    check(shipment.getShipmentId() == "SHP-100", "shipmentId trimmed");
    check(shipment.getShippingLineId() == "LINE-ONE", "shippingLineId trimmed");
    check(shipment.getRouteId() == "ROUTE-01", "routeId trimmed");
    check(!shipment.getContainerId().has_value(), "initial containerId is nullopt");
    check(shipment.getStatus() == ShipmentStatus::BookingIssued, "initial status is BookingIssued");
    check(shipment.getCreatedAt() == created, "createdAt matches");
    check(!shipment.getDepartedAt().has_value(), "initial departedAt is nullopt");
    check(!shipment.getArrivedAt().has_value(), "initial arrivedAt is nullopt");
    check(!shipment.getCompletedAt().has_value(), "initial completedAt is nullopt");
    check(!shipment.getCancelledAt().has_value(), "initial cancelledAt is nullopt");
    check(shipment.getSurcharges().empty(), "initial surcharges empty");
    check(!shipment.getCancellationFee().has_value(), "initial cancellationFee is nullopt");

    // Từ chối ID rỗng, toàn khoảng trắng hoặc chứa khoảng trắng bên trong.
    checkThrows<std::invalid_argument>(
        [&] { Shipment("", "LINE-01", "ROUTE-01", created); },
        "empty shipmentId rejected");
    checkThrows<std::invalid_argument>(
        [&] { Shipment("  \t ", "LINE-01", "ROUTE-01", created); },
        "blank shipmentId rejected");
    checkThrows<std::invalid_argument>(
        [&] { Shipment("SHP 01", "LINE-01", "ROUTE-01", created); },
        "internal space in shipmentId rejected");
    checkThrows<std::invalid_argument>(
        [&] { Shipment("SHP-01", "", "ROUTE-01", created); },
        "empty shippingLineId rejected");
    checkThrows<std::invalid_argument>(
        [&] { Shipment("SHP-01", "LINE\t01", "ROUTE-01", created); },
        "internal tab in shippingLineId rejected");
    checkThrows<std::invalid_argument>(
        [&] { Shipment("SHP-01", "LINE-01", "   ", created); },
        "blank routeId rejected");
    checkThrows<std::invalid_argument>(
        [&] { Shipment("SHP-01", "LINE-01", "ROUTE 01", created); },
        "internal space in routeId rejected");
}

void testContainerAssignmentAndDetachment() {
    const DateTime t0 = baseTime();
    const DateTime t1(2026, 12, 19, 9, 0, 0);
    const DateTime t2(2026, 12, 20, 9, 0, 0);
    const DateTime t3(2026, 12, 21, 9, 0, 0);

    Shipment shipment = makeSampleShipment("SHP-CONT");

    // Từ chối thu hồi khi chưa gắn container.
    checkThrows<std::logic_error>(
        [&] { shipment.detachContainer(); },
        "detach without container rejected");

    // Từ chối mã container không hợp lệ.
    checkThrows<std::invalid_argument>(
        [&] { shipment.assignContainer(""); },
        "empty containerId rejected");
    checkThrows<std::invalid_argument>(
        [&] { shipment.assignContainer("  \t "); },
        "blank containerId rejected");
    checkThrows<std::invalid_argument>(
        [&] { shipment.assignContainer("MSKU 123456"); },
        "internal space in containerId rejected");
    check(!shipment.getContainerId().has_value(), "containerId stays nullopt after invalid assign");

    // Gắn hợp lệ ở BookingIssued.
    shipment.assignContainer("  MSKU1234567 \t");
    check(shipment.getContainerId().has_value() &&
              *shipment.getContainerId() == "MSKU1234567",
          "containerId assigned and trimmed");

    // EC-6: từ chối gắn đè khi đã có container (ưu tiên kiểm tra tiền điều kiện trạng thái trước định dạng ID).
    checkThrows<std::logic_error>(
        [&] { shipment.assignContainer("MSKU7654321"); },
        "overwrite container rejected");
    checkThrows<std::logic_error>(
        [&] { shipment.assignContainer(""); },
        "overwrite container with blank id throws logic_error before input validation");
    check(*shipment.getContainerId() == "MSKU1234567", "original containerId preserved");

    // YC5: cho phép detach ở BookingIssued rồi gắn lại mã mới.
    shipment.detachContainer();
    check(!shipment.getContainerId().has_value(), "container detached in BookingIssued");
    check(shipment.getStatus() == ShipmentStatus::BookingIssued, "status preserved after detach");
    shipment.assignContainer("MSKU7654321");
    check(*shipment.getContainerId() == "MSKU7654321", "new container assigned after detach");

    // Chuyển sang InTransit: cấm assign và cấm detach.
    shipment.advanceStatus(ShipmentStatus::InTransit, t1);
    checkThrows<std::logic_error>(
        [&] { shipment.assignContainer("MSKU0000000"); },
        "assign rejected in InTransit");
    checkThrows<std::logic_error>(
        [&] { shipment.detachContainer(); },
        "detach rejected in InTransit");
    check(*shipment.getContainerId() == "MSKU7654321", "container preserved in InTransit");

    // Chuyển sang ArrivedAtPort: cấm assign và cấm detach.
    shipment.advanceStatus(ShipmentStatus::ArrivedAtPort, t2);
    checkThrows<std::logic_error>(
        [&] { shipment.assignContainer("MSKU0000000"); },
        "assign rejected in ArrivedAtPort");
    checkThrows<std::logic_error>(
        [&] { shipment.detachContainer(); },
        "detach rejected in ArrivedAtPort");

    // Chuyển sang Completed: cấm assign (kiểm tra trạng thái trước tham số), C-19 cho phép detach.
    shipment.advanceStatus(ShipmentStatus::Completed, t3);
    checkThrows<std::logic_error>(
        [&] { shipment.assignContainer("MSKU0000000"); },
        "assign rejected in Completed");
    checkThrows<std::logic_error>(
        [&] { shipment.assignContainer(""); },
        "assign with blank id in Completed throws logic_error before input validation");
    shipment.detachContainer();
    check(!shipment.getContainerId().has_value(), "detach allowed in Completed");
    check(shipment.getStatus() == ShipmentStatus::Completed, "Completed status preserved");
    check(shipment.getCompletedAt() == t3, "completedAt preserved after detach");
    check(shipment.getCreatedAt() == t0, "createdAt preserved after detach");

    // C-19: detach thành công khi Cancelled.
    Shipment cancelledShipment = makeSampleShipment("SHP-CANCEL-DETACH");
    cancelledShipment.assignContainer("CONT-999");
    cancelledShipment.cancel(Money(500000), t1);
    check(cancelledShipment.getContainerId().has_value(), "cancel preserves containerId for service");
    checkThrows<std::logic_error>(
        [&] { cancelledShipment.assignContainer("CONT-888"); },
        "assign rejected in Cancelled");
    cancelledShipment.detachContainer();
    check(!cancelledShipment.getContainerId().has_value(), "detach allowed in Cancelled");
    check(cancelledShipment.getStatus() == ShipmentStatus::Cancelled, "Cancelled status preserved");
    check(cancelledShipment.getCancellationFee() == Money(500000), "fee preserved after detach");
}

void testSequentialAdvanceAndTimeMonotonicity() {
    const DateTime t0 = baseTime();
    const DateTime beforeT0(2026, 12, 19, 7, 59, 59);
    const DateTime t1 = t0; // Biên bằng: departedAt == createdAt được phép.
    const DateTime t2(2026, 12, 20, 10, 0, 0);
    const DateTime beforeT2(2026, 12, 20, 9, 59, 59);
    const DateTime t3(2026, 12, 21, 12, 0, 0);
    const DateTime beforeT3(2026, 12, 21, 11, 59, 59);

    Shipment shipment = makeSampleShipment("SHP-SEQ");

    // EC-2: không được lên InTransit khi chưa gắn container.
    checkThrows<std::logic_error>(
        [&] { shipment.advanceStatus(ShipmentStatus::InTransit, t1); },
        "InTransit without container rejected");
    check(shipment.getStatus() == ShipmentStatus::BookingIssued, "status unchanged after EC-2");
    check(!shipment.getDepartedAt().has_value(), "departedAt still nullopt");

    // Từ chối nhảy bước, giữ nguyên, truyền Cancelled hoặc enum ngoài dải.
    shipment.assignContainer("MSKU1111111");
    checkThrows<std::logic_error>(
        [&] { shipment.advanceStatus(ShipmentStatus::ArrivedAtPort, t2); },
        "skip to ArrivedAtPort rejected");
    checkThrows<std::logic_error>(
        [&] { shipment.advanceStatus(ShipmentStatus::Completed, t3); },
        "skip to Completed rejected");
    checkThrows<std::logic_error>(
        [&] { shipment.advanceStatus(ShipmentStatus::BookingIssued, t1); },
        "self-transition BookingIssued rejected");
    checkThrows<std::logic_error>(
        [&] { shipment.advanceStatus(ShipmentStatus::Cancelled, t1); },
        "Cancelled via advanceStatus rejected");
    checkThrows<std::invalid_argument>(
        [&] { shipment.advanceStatus(static_cast<ShipmentStatus>(99), t1); },
        "out-of-range ShipmentStatus rejected");
    check(shipment.getStatus() == ShipmentStatus::BookingIssued, "status unchanged after rejections");

    // EC-3: thời gian sớm hơn createdAt.
    checkThrows<std::invalid_argument>(
        [&] { shipment.advanceStatus(ShipmentStatus::InTransit, beforeT0); },
        "departedAt earlier than createdAt rejected");
    check(shipment.getStatus() == ShipmentStatus::BookingIssued, "status unchanged after bad time");
    check(!shipment.getDepartedAt().has_value(), "departedAt remains nullopt");

    // Bước 1: BookingIssued -> InTransit.
    shipment.advanceStatus(ShipmentStatus::InTransit, t1);
    check(shipment.getStatus() == ShipmentStatus::InTransit, "transitioned to InTransit");
    check(shipment.getDepartedAt() == t1, "departedAt recorded at equality boundary");

    // Từ chối lùi bước, nhảy bước, giữ nguyên.
    checkThrows<std::logic_error>(
        [&] { shipment.advanceStatus(ShipmentStatus::BookingIssued, t2); },
        "backward transition InTransit -> BookingIssued rejected");
    checkThrows<std::logic_error>(
        [&] { shipment.advanceStatus(ShipmentStatus::Completed, t3); },
        "skip InTransit -> Completed rejected");
    checkThrows<std::logic_error>(
        [&] { shipment.advanceStatus(ShipmentStatus::InTransit, t2); },
        "self-transition InTransit rejected");

    // Bước 2: InTransit -> ArrivedAtPort.
    const DateTime beforeT1(2026, 12, 19, 7, 59, 59);
    checkThrows<std::invalid_argument>(
        [&] { shipment.advanceStatus(ShipmentStatus::ArrivedAtPort, beforeT1); },
        "arrivedAt earlier than departedAt rejected");
    check(shipment.getStatus() == ShipmentStatus::InTransit, "status preserved after bad arrivedAt");
    check(!shipment.getArrivedAt().has_value(), "arrivedAt remains nullopt");

    shipment.advanceStatus(ShipmentStatus::ArrivedAtPort, t2);
    check(shipment.getStatus() == ShipmentStatus::ArrivedAtPort, "transitioned to ArrivedAtPort");
    check(shipment.getArrivedAt() == t2, "arrivedAt recorded");

    // Từ chối lùi bước, giữ nguyên, sai thời gian.
    checkThrows<std::logic_error>(
        [&] { shipment.advanceStatus(ShipmentStatus::InTransit, t3); },
        "backward ArrivedAtPort -> InTransit rejected");
    checkThrows<std::invalid_argument>(
        [&] { shipment.advanceStatus(ShipmentStatus::Completed, beforeT2); },
        "completedAt earlier than arrivedAt rejected");
    check(shipment.getStatus() == ShipmentStatus::ArrivedAtPort, "status preserved after bad completedAt");
    check(!shipment.getCompletedAt().has_value(), "completedAt remains nullopt");

    // Bước 3: ArrivedAtPort -> Completed.
    shipment.advanceStatus(ShipmentStatus::Completed, t3);
    check(shipment.getStatus() == ShipmentStatus::Completed, "transitioned to Completed");
    check(shipment.getCompletedAt() == t3, "completedAt recorded");

    // Từ chối mọi cập nhật sau khi Completed.
    checkThrows<std::logic_error>(
        [&] { shipment.advanceStatus(ShipmentStatus::Completed, t3); },
        "advance from Completed rejected");
    checkThrows<std::logic_error>(
        [&] { shipment.advanceStatus(ShipmentStatus::ArrivedAtPort, beforeT3); },
        "backward from Completed rejected");
    check(shipment.getStatus() == ShipmentStatus::Completed, "remains Completed");
    check(shipment.getCompletedAt() == t3, "completedAt preserved");
}

void testCancelBehavior() {
    const DateTime t0 = baseTime();
    const DateTime beforeT0(2026, 12, 19, 7, 59, 59);
    const DateTime t1(2026, 12, 19, 10, 0, 0);

    // EC-5: hủy thành công khi chưa có container.
    // Money(0) kiểm tra biên > Money(0) của Shipment::cancel; Money(-100) bị chặn từ constructor Money.
    Shipment withoutContainer = makeSampleShipment("SHP-CAN-1");
    checkThrows<std::invalid_argument>(
        [&] { withoutContainer.cancel(Money(0), t1); },
        "cancel rejects zero fee (EC-8)");
    checkThrows<std::invalid_argument>(
        [&] { withoutContainer.cancel(Money(-100), t1); },
        "cancel rejects negative fee");
    checkThrows<std::invalid_argument>(
        [&] { withoutContainer.cancel(Money(100000), beforeT0); },
        "cancel rejects time earlier than createdAt (EC-3)");
    check(withoutContainer.getStatus() == ShipmentStatus::BookingIssued,
          "status unchanged after rejected cancel");
    check(!withoutContainer.getCancellationFee().has_value(), "fee still nullopt");
    check(!withoutContainer.getCancelledAt().has_value(), "cancelledAt still nullopt");

    withoutContainer.cancel(Money(100000), t0); // Biên bằng createdAt.
    check(withoutContainer.getStatus() == ShipmentStatus::Cancelled, "cancelled without container");
    check(withoutContainer.getCancellationFee() == Money(100000), "cancellationFee recorded");
    check(withoutContainer.getCancelledAt() == t0, "cancelledAt recorded");

    // EC-4: từ chối hủy lặp lại và advance từ Cancelled.
    checkThrows<std::logic_error>(
        [&] { withoutContainer.cancel(Money(200000), t1); },
        "repeated cancel rejected");
    checkThrows<std::logic_error>(
        [&] { withoutContainer.advanceStatus(ShipmentStatus::InTransit, t1); },
        "advance from Cancelled rejected");
    check(withoutContainer.getCancellationFee() == Money(100000), "original fee preserved");
    check(withoutContainer.getCancelledAt() == t0, "original cancelledAt preserved");

    // Hủy thành công khi đang có container.
    Shipment withContainer = makeSampleShipment("SHP-CAN-2");
    withContainer.assignContainer("CONT-123");
    withContainer.cancel(Money(250000), t1);
    check(withContainer.getStatus() == ShipmentStatus::Cancelled, "cancelled with container");
    check(withContainer.getContainerId().has_value() && *withContainer.getContainerId() == "CONT-123",
          "containerId still attached until detachContainer()");

    // Từ chối hủy khi đã InTransit, ArrivedAtPort, Completed.
    Shipment active = makeSampleShipment("SHP-ACTIVE");
    active.assignContainer("CONT-456");
    active.advanceStatus(ShipmentStatus::InTransit, t1);
    checkThrows<std::logic_error>(
        [&] { active.cancel(Money(100000), t1); },
        "cancel rejected in InTransit");
    active.advanceStatus(ShipmentStatus::ArrivedAtPort, t1);
    checkThrows<std::logic_error>(
        [&] { active.cancel(Money(100000), t1); },
        "cancel rejected in ArrivedAtPort");
    active.advanceStatus(ShipmentStatus::Completed, t1);
    checkThrows<std::logic_error>(
        [&] { active.cancel(Money(100000), t1); },
        "cancel rejected in Completed");
}

void testSurchargesManagement() {
    const SurchargeType type0 = kSurchargeTypes[0].type;
    const SurchargeType type1 = kSurchargeTypes[1].type;
    const DateTime t0 = baseTime();
    const DateTime beforeT0(2026, 12, 19, 7, 59, 59);
    const DateTime t1(2026, 12, 19, 11, 0, 0);

    Shipment shipment = makeSampleShipment("SHP-SUR");
    SurchargeRecord rec0(type0, Money(300000), t0, std::string("First surcharge"));
    SurchargeRecord rec1(type1, Money(150000), t1);
    SurchargeRecord recBefore(type1, Money(150000), beforeT0);

    // Từ chối recordedAt < createdAt.
    checkThrows<std::invalid_argument>(
        [&] { shipment.addSurcharge(recBefore); },
        "surcharge recordedAt earlier than createdAt rejected");
    check(shipment.getSurcharges().empty(), "surcharges unchanged after bad recordedAt");

    // Thêm nhiều loại khác nhau thành công.
    shipment.addSurcharge(rec0);
    shipment.addSurcharge(rec1);
    check(shipment.getSurcharges().size() == 2, "two distinct surcharges added");

    // C-24: từ chối trùng SurchargeType.
    SurchargeRecord dupType0(type0, Money(999000), t1, std::string("Duplicate"));
    checkThrows<std::logic_error>(
        [&] { shipment.addSurcharge(dupType0); },
        "duplicate SurchargeType rejected");
    check(shipment.getSurcharges().size() == 2, "surcharges size unchanged after duplicate");

    // Xóa đúng loại tồn tại và giữ nguyên phần tử còn lại (YC5).
    shipment.removeSurcharge(type0);
    check(shipment.getSurcharges().size() == 1, "one surcharge remains after remove");
    check(shipment.getSurcharges()[0] == rec1, "remaining surcharge matches rec1");

    // Từ chối xóa loại không tồn tại hoặc enum ngoài dải.
    checkThrows<std::logic_error>(
        [&] { shipment.removeSurcharge(type0); },
        "removing non-existent surcharge rejected");
    checkThrows<std::invalid_argument>(
        [&] { shipment.removeSurcharge(static_cast<SurchargeType>(99)); },
        "removing out-of-range SurchargeType rejected");

    // Khóa thêm/xóa sau khi Cancelled.
    shipment.cancel(Money(400000), t1);
    checkThrows<std::logic_error>(
        [&] { shipment.addSurcharge(rec0); },
        "addSurcharge rejected when Cancelled");
    checkThrows<std::logic_error>(
        [&] { shipment.removeSurcharge(type1); },
        "removeSurcharge rejected when Cancelled");
    check(shipment.getSurcharges().size() == 1 && shipment.getSurcharges()[0] == rec1,
          "surcharges preserved after rejected mutations on Cancelled shipment");
}

void testEntityEqualityAndCopyMoveIndependence() {
    const SurchargeType type0 = kSurchargeTypes[0].type;
    const DateTime t0 = baseTime();
    const DateTime t1(2026, 12, 19, 10, 0, 0);

    Shipment s1("SHP-200", "LINE-A", "ROUTE-A", t0);
    Shipment s2("SHP-200", "LINE-B", "ROUTE-B", t1);
    Shipment s3("SHP-300", "LINE-A", "ROUTE-A", t0);

    check(s1 == s2, "shipments with same shipmentId are equal");
    check(!(s1 != s2), "operator!= consistent for equal shipments");
    check(s1 != s3, "shipments with different shipmentId are not equal");
    check(!(s1 == s3), "operator== consistent for different shipments");

    // Kiểm tra Copy độc lập (working-copy semantics).
    s1.assignContainer("CONT-ORIG");
    s1.addSurcharge(SurchargeRecord(type0, Money(50000), t0));
    Shipment copy = s1;
    copy.detachContainer();
    copy.removeSurcharge(type0);
    check(s1.getContainerId().has_value() && *s1.getContainerId() == "CONT-ORIG",
          "original containerId unaffected by copy mutation");
    check(s1.getSurcharges().size() == 1,
          "original surcharges unaffected by copy mutation");
    check(!copy.getContainerId().has_value() && copy.getSurcharges().empty(),
          "copy mutated independently");

    // Kiểm tra Move độc lập.
    Shipment moved = std::move(copy);
    check(moved.getShipmentId() == "SHP-200", "moved shipmentId preserved");
    check(moved.getStatus() == ShipmentStatus::BookingIssued, "moved status preserved");
}

void testRehydrateValidAndInvalidCases() {
    const DateTime t0 = baseTime();
    const DateTime beforeT0(2026, 12, 19, 7, 59, 59);
    const DateTime t1(2026, 12, 19, 10, 0, 0);
    const DateTime t2(2026, 12, 20, 10, 0, 0);
    const DateTime t3(2026, 12, 21, 10, 0, 0);
    const SurchargeRecord s0(SurchargeType::THC, Money(200000), t0, std::string("THC note"));
    const SurchargeRecord s1(SurchargeType::SealFee, Money(50000), t1);

    // 1. BookingIssued (có hoặc không có container).
    {
        Shipment s = Shipment::rehydrate(
            "SHP-R1", "LINE-1", "ROUTE-1", std::nullopt,
            ShipmentStatus::BookingIssued, t0,
            std::nullopt, std::nullopt, std::nullopt, std::nullopt,
            {s0}, std::nullopt);
        check(s.getStatus() == ShipmentStatus::BookingIssued, "rehydrate BookingIssued");
        check(!s.getContainerId().has_value(), "rehydrate BookingIssued without container");
        check(s.getSurcharges().size() == 1, "rehydrate BookingIssued surcharge preserved");
    }

    // 2. InTransit (bắt buộc có container & departedAt).
    {
        Shipment s = Shipment::rehydrate(
            "SHP-R2", "LINE-1", "ROUTE-1", std::string("CONT-01"),
            ShipmentStatus::InTransit, t0,
            t1, std::nullopt, std::nullopt, std::nullopt,
            {s0, s1}, std::nullopt);
        check(s.getStatus() == ShipmentStatus::InTransit, "rehydrate InTransit");
        check(s.getContainerId() == std::optional<std::string>("CONT-01"), "rehydrate InTransit container");
        check(s.getDepartedAt() == t1, "rehydrate InTransit departedAt");
    }

    // 3. ArrivedAtPort (bắt buộc có container, departedAt, arrivedAt).
    {
        Shipment s = Shipment::rehydrate(
            "SHP-R3", "LINE-1", "ROUTE-1", std::string("CONT-02"),
            ShipmentStatus::ArrivedAtPort, t0,
            t1, t2, std::nullopt, std::nullopt,
            {}, std::nullopt);
        check(s.getStatus() == ShipmentStatus::ArrivedAtPort, "rehydrate ArrivedAtPort");
        check(s.getArrivedAt() == t2, "rehydrate ArrivedAtPort arrivedAt");
    }

    // 4. Completed: hợp lệ cả khi đã thu hồi container (nullopt) lẫn khi vẫn còn gắn container.
    {
        Shipment detached = Shipment::rehydrate(
            "SHP-R4A", "LINE-1", "ROUTE-1", std::nullopt,
            ShipmentStatus::Completed, t0,
            t1, t2, t3, std::nullopt,
            {s0}, std::nullopt);
        check(detached.getStatus() == ShipmentStatus::Completed, "rehydrate Completed detached");
        check(!detached.getContainerId().has_value(), "rehydrate Completed container nullopt");
        check(detached.getCompletedAt() == t3, "rehydrate Completed completedAt");

        Shipment attached = Shipment::rehydrate(
            "SHP-R4B", "LINE-1", "ROUTE-1", std::string("CONT-03"),
            ShipmentStatus::Completed, t0,
            t1, t2, t3, std::nullopt,
            {}, std::nullopt);
        check(attached.getContainerId() == std::optional<std::string>("CONT-03"),
              "rehydrate Completed with container still attached");
    }

    // 5. Cancelled: hợp lệ cả khi không có container lẫn khi vẫn còn gắn container, có thể kèm phụ phí ghi trước khi hủy.
    {
        Shipment detached = Shipment::rehydrate(
            "SHP-R5A", "LINE-1", "ROUTE-1", std::nullopt,
            ShipmentStatus::Cancelled, t0,
            std::nullopt, std::nullopt, std::nullopt, t1,
            {s0}, Money(300000));
        check(detached.getStatus() == ShipmentStatus::Cancelled, "rehydrate Cancelled detached");
        check(detached.getCancelledAt() == t1, "rehydrate Cancelled cancelledAt");
        check(detached.getCancellationFee() == Money(300000), "rehydrate Cancelled fee");
        check(detached.getSurcharges().size() == 1, "rehydrate Cancelled preserves prior surcharge");

        Shipment attached = Shipment::rehydrate(
            "SHP-R5B", "LINE-1", "ROUTE-1", std::string("CONT-04"),
            ShipmentStatus::Cancelled, t0,
            std::nullopt, std::nullopt, std::nullopt, t0,
            {s0}, Money(150000));
        check(attached.getContainerId() == std::optional<std::string>("CONT-04"),
              "rehydrate Cancelled with container still attached");
        check(attached.getSurcharges().size() == 1,
              "rehydrate Cancelled allows surcharge with recordedAt == cancelledAt");
    }

    // Các ca vi phạm bất biến phải bị từ chối bằng std::invalid_argument.
    checkThrows<std::invalid_argument>(
        [&] {
            (void)Shipment::rehydrate(
                "SHP-BAD1", "LINE-1", "ROUTE-1", std::nullopt,
                static_cast<ShipmentStatus>(99), t0,
                std::nullopt, std::nullopt, std::nullopt, std::nullopt,
                {}, std::nullopt);
        },
        "rehydrate rejects invalid ShipmentStatus");

    checkThrows<std::invalid_argument>(
        [&] {
            (void)Shipment::rehydrate(
                "SHP-BAD2", "LINE-1", "ROUTE-1", std::nullopt,
                ShipmentStatus::InTransit, t0,
                t1, std::nullopt, std::nullopt, std::nullopt,
                {}, std::nullopt);
        },
        "rehydrate rejects InTransit without container");

    checkThrows<std::invalid_argument>(
        [&] {
            (void)Shipment::rehydrate(
                "SHP-BAD3", "LINE-1", "ROUTE-1", std::nullopt,
                ShipmentStatus::ArrivedAtPort, t0,
                t1, t2, std::nullopt, std::nullopt,
                {}, std::nullopt);
        },
        "rehydrate rejects ArrivedAtPort without container");

    checkThrows<std::invalid_argument>(
        [&] {
            (void)Shipment::rehydrate(
                "SHP-BAD4", "LINE-1", "ROUTE-1", std::string("CONT-01"),
                ShipmentStatus::BookingIssued, t0,
                t1, std::nullopt, std::nullopt, std::nullopt,
                {}, std::nullopt);
        },
        "rehydrate rejects BookingIssued with departedAt");

    checkThrows<std::invalid_argument>(
        [&] {
            (void)Shipment::rehydrate(
                "SHP-BAD5", "LINE-1", "ROUTE-1", std::nullopt,
                ShipmentStatus::Completed, t0,
                t2, t1, t3, std::nullopt,
                {}, std::nullopt);
        },
        "rehydrate rejects non-monotonic milestones (arrivedAt < departedAt)");

    checkThrows<std::invalid_argument>(
        [&] {
            (void)Shipment::rehydrate(
                "SHP-BAD6", "LINE-1", "ROUTE-1", std::nullopt,
                ShipmentStatus::Completed, t0,
                t1, t2, t3, std::nullopt,
                {}, Money(100000));
        },
        "rehydrate rejects Completed with cancellationFee");

    checkThrows<std::invalid_argument>(
        [&] {
            (void)Shipment::rehydrate(
                "SHP-BAD7", "LINE-1", "ROUTE-1", std::nullopt,
                ShipmentStatus::Cancelled, t0,
                std::nullopt, std::nullopt, std::nullopt, t1,
                {}, Money(0));
        },
        "rehydrate rejects Cancelled with zero cancellationFee");

    checkThrows<std::invalid_argument>(
        [&] {
            (void)Shipment::rehydrate(
                "SHP-BAD8", "LINE-1", "ROUTE-1", std::nullopt,
                ShipmentStatus::Cancelled, t0,
                t1, std::nullopt, std::nullopt, t2,
                {}, Money(100000));
        },
        "rehydrate rejects Cancelled with departedAt");

    checkThrows<std::invalid_argument>(
        [&] {
            (void)Shipment::rehydrate(
                "SHP-BAD9", "LINE-1", "ROUTE-1", std::nullopt,
                ShipmentStatus::BookingIssued, t0,
                std::nullopt, std::nullopt, std::nullopt, std::nullopt,
                {SurchargeRecord(SurchargeType::THC, Money(1000), beforeT0)}, std::nullopt);
        },
        "rehydrate rejects surcharge recordedAt < createdAt");

    checkThrows<std::invalid_argument>(
        [&] {
            (void)Shipment::rehydrate(
                "SHP-BAD10", "LINE-1", "ROUTE-1", std::nullopt,
                ShipmentStatus::BookingIssued, t0,
                std::nullopt, std::nullopt, std::nullopt, std::nullopt,
                {s0, SurchargeRecord(SurchargeType::THC, Money(5000), t1)}, std::nullopt);
        },
        "rehydrate rejects duplicate SurchargeType");

    checkThrows<std::invalid_argument>(
        [&] {
            (void)Shipment::rehydrate(
                "SHP-BAD11", "LINE-1", "ROUTE-1", std::nullopt,
                ShipmentStatus::Cancelled, t0,
                std::nullopt, std::nullopt, std::nullopt, t1,
                {SurchargeRecord(SurchargeType::THC, Money(1000), t2)}, Money(100000));
        },
        "rehydrate rejects Cancelled surcharge with recordedAt > cancelledAt");
}

} // namespace

int main() {
    testConstructionAndIdentifierValidation();
    testContainerAssignmentAndDetachment();
    testSequentialAdvanceAndTimeMonotonicity();
    testCancelBehavior();
    testSurchargesManagement();
    testEntityEqualityAndCopyMoveIndependence();
    testRehydrateValidAndInvalidCases();

    if (g_failedChecks != 0) {
        std::cerr << "ShipmentTest failed with " << g_failedChecks << " error(s).\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
