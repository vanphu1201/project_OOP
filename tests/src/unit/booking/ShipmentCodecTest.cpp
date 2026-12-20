#include "infrastructure/persistence/codecs/ShipmentCodec.h"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using logistics::DateTime;
using logistics::Money;
using logistics::Shipment;
using logistics::ShipmentCodec;
using logistics::ShipmentStatus;
using logistics::SurchargeRecord;
using logistics::SurchargeType;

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

bool sameShipment(const Shipment& a, const Shipment& b) {
    return a.getShipmentId() == b.getShipmentId() &&
           a.getShippingLineId() == b.getShippingLineId() &&
           a.getRouteId() == b.getRouteId() &&
           a.getContainerId() == b.getContainerId() &&
           a.getStatus() == b.getStatus() &&
           a.getCreatedAt() == b.getCreatedAt() &&
           a.getDepartedAt() == b.getDepartedAt() &&
           a.getArrivedAt() == b.getArrivedAt() &&
           a.getCompletedAt() == b.getCompletedAt() &&
           a.getCancelledAt() == b.getCancelledAt() &&
           a.getSurcharges() == b.getSurcharges() &&
           a.getCancellationFee() == b.getCancellationFee();
}

struct TempDirGuard {
    std::filesystem::path dir;

    explicit TempDirGuard(const std::string& name)
        : dir(std::filesystem::temp_directory_path() / name) {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
        std::filesystem::create_directories(dir);
    }

    ~TempDirGuard() noexcept {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }
};

void testRoundTripAllFiveStatusesAndNestedDelimiters() {
    const DateTime t0(2026, 12, 19, 8, 0, 0);
    const DateTime t1(2026, 12, 19, 12, 0, 0);
    const DateTime t2(2026, 12, 21, 9, 30, 0);
    const DateTime t3(2026, 12, 23, 16, 45, 0);

    // 1. BookingIssued chưa gắn container, không phụ phí.
    Shipment sIssued("BKG-0001", "LINE-1", "ROUTE-1", t0);

    // 2. InTransit có container và 2 phụ phí (một cái có description chứa mọi delimiter & backslash, một cái nullopt).
    Shipment sInTransit("BKG-0002", "LINE-1", "ROUTE-1", t0);
    sInTransit.assignContainer("CONT-0002");
    sInTransit.addSurcharge(SurchargeRecord(
        SurchargeType::THC,
        Money(3500000),
        t0,
        std::string("Phí xếp dỡ|Cảng Cát Lái;Lô A,B\\C\\,D\\;E\\|F\nDòng 2\rKết thúc\\")));
    sInTransit.addSurcharge(SurchargeRecord(
        SurchargeType::SealFee,
        Money(250000),
        t1,
        std::nullopt));
    sInTransit.advanceStatus(ShipmentStatus::InTransit, t1);

    // 3. ArrivedAtPort.
    Shipment sArrived("BKG-0003", "LINE-2", "ROUTE-2", t0);
    sArrived.assignContainer("CONT-0003");
    sArrived.advanceStatus(ShipmentStatus::InTransit, t1);
    sArrived.advanceStatus(ShipmentStatus::ArrivedAtPort, t2);

    // 4a. Completed đã thu hồi container (containerId == nullopt theo C-19).
    Shipment sCompletedDetached("BKG-0004", "LINE-2", "ROUTE-2", t0);
    sCompletedDetached.assignContainer("CONT-0004");
    sCompletedDetached.addSurcharge(SurchargeRecord(
        SurchargeType::BillOfLadingFee, Money(800000), t2, std::string("Phí B/L chuẩn")));
    sCompletedDetached.advanceStatus(ShipmentStatus::InTransit, t1);
    sCompletedDetached.advanceStatus(ShipmentStatus::ArrivedAtPort, t2);
    sCompletedDetached.advanceStatus(ShipmentStatus::Completed, t3);
    sCompletedDetached.detachContainer();

    // 4b. Completed vẫn còn gắn container.
    Shipment sCompletedAttached("BKG-0005", "LINE-2", "ROUTE-2", t0);
    sCompletedAttached.assignContainer("CONT-0005");
    sCompletedAttached.advanceStatus(ShipmentStatus::InTransit, t1);
    sCompletedAttached.advanceStatus(ShipmentStatus::ArrivedAtPort, t2);
    sCompletedAttached.advanceStatus(ShipmentStatus::Completed, t3);

    // 5a. Cancelled đã thu hồi container, còn phụ phí ghi trước khi hủy.
    Shipment sCancelledDetached("BKG-0006", "LINE-3", "ROUTE-3", t0);
    sCancelledDetached.assignContainer("CONT-0006");
    sCancelledDetached.addSurcharge(SurchargeRecord(
        SurchargeType::THC, Money(1000000), t0, std::string("Ghi trước khi hủy, có;dấu|")));
    sCancelledDetached.cancel(Money(2000000), t1);
    sCancelledDetached.detachContainer();

    // 5b. Cancelled vẫn còn container (chưa detach).
    Shipment sCancelledAttached("BKG-0007", "LINE-3", "ROUTE-3", t0);
    sCancelledAttached.assignContainer("CONT-0007");
    sCancelledAttached.cancel(Money(500000), t0);

    const std::vector<Shipment> originals = {
        sIssued,
        sInTransit,
        sArrived,
        sCompletedDetached,
        sCompletedAttached,
        sCancelledDetached,
        sCancelledAttached
    };

    for (const Shipment& orig : originals) {
        const std::string line = ShipmentCodec::serializeLine(orig);
        check(line.find('\n') == std::string::npos && line.find('\r') == std::string::npos,
              "serialized Shipment stays single-line");
        const Shipment decoded = ShipmentCodec::deserializeLine(line);
        check(sameShipment(orig, decoded), "Shipment single-line round-trip exact");
    }

    // P2-06: Gọi trực tiếp deserializeLine() với '\r' cuối dòng và UTF-8 BOM "\xEF\xBB\xBF".
    for (const Shipment& orig : {sIssued, sInTransit}) {
        const std::string rawLine = ShipmentCodec::serializeLine(orig);
        check(sameShipment(orig, ShipmentCodec::deserializeLine(rawLine + "\r")),
              "P2-06: ShipmentCodec::deserializeLine strips trailing CR");
        check(sameShipment(orig,
                           ShipmentCodec::deserializeLine(std::string("\xEF\xBB\xBF") + rawLine)),
              "P2-06: ShipmentCodec::deserializeLine strips UTF-8 BOM prefix");
        check(sameShipment(orig,
                           ShipmentCodec::deserializeLine(
                               std::string("\xEF\xBB\xBF") + rawLine + "\r")),
              "P2-06: ShipmentCodec::deserializeLine strips both UTF-8 BOM and trailing CR");
    }

    // Stream round-trip.
    std::ostringstream out;
    ShipmentCodec::writeAll(out, originals);
    std::istringstream in(out.str());
    const std::vector<Shipment> loaded = ShipmentCodec::readAll(in);
    check(loaded.size() == originals.size(), "Shipment readAll count matches");
    for (std::size_t i = 0; i < originals.size(); ++i) {
        check(sameShipment(originals[i], loaded[i]), "Shipment stream round-trip exact");
    }

    // File persistence + ghi đè nguyên tử + đường dẫn thư mục.
    TempDirGuard guard("logistics_fcl_shipment_codec_test");
    const std::filesystem::path filePath = guard.dir / "shipments.dat";
    check(ShipmentCodec::loadFromFile(filePath).empty(), "missing shipments file returns empty");

    ShipmentCodec::saveToFile(filePath, originals);
    const std::vector<Shipment> disk1 = ShipmentCodec::loadFromFile(filePath);
    check(disk1.size() == originals.size() && sameShipment(disk1[3], sCompletedDetached),
          "Shipment file round-trip matches");

    ShipmentCodec::saveToFile(filePath, std::vector<const Shipment*>{&sCancelledDetached});
    const std::vector<Shipment> disk2 = ShipmentCodec::loadFromFile(filePath);
    check(disk2.size() == 1 && sameShipment(disk2[0], sCancelledDetached),
          "Shipment atomic overwrite matches");

    checkThrows<std::runtime_error>(
        [&] { (void)ShipmentCodec::loadFromFile(guard.dir); },
        "loadFromFile rejects directory path");
}

void testCorruptedAndInvalidData() {
    // Sai số cột.
    checkThrows<std::runtime_error>(
        [] {
            (void)ShipmentCodec::deserializeLine(
                "SHP-1|LINE-1|ROUTE-1||BookingIssued|2026-12-19 08:00:00|||||");
        },
        "reject 11-column Shipment line");
    checkThrows<std::runtime_error>(
        [] {
            (void)ShipmentCodec::deserializeLine(
                "SHP-1|LINE-1|ROUTE-1||BookingIssued|2026-12-19 08:00:00|||||||EXTRA");
        },
        "reject 13-column Shipment line");

    // Sai ShipmentStatus.
    checkThrows<std::runtime_error>(
        [] {
            (void)ShipmentCodec::deserializeLine(
                "SHP-1|LINE-1|ROUTE-1||InProgress|2026-12-19 08:00:00||||||");
        },
        "reject invalid ShipmentStatus");

    // InTransit thiếu container.
    checkThrows<std::invalid_argument>(
        [] {
            (void)ShipmentCodec::deserializeLine(
                "SHP-1|LINE-1|ROUTE-1||InTransit|2026-12-19 08:00:00|2026-12-19 10:00:00|||||");
        },
        "reject InTransit without container");

    // Mốc thời gian ngược chiều hoặc thừa mốc trái trạng thái.
    checkThrows<std::invalid_argument>(
        [] {
            (void)ShipmentCodec::deserializeLine(
                "SHP-1|LINE-1|ROUTE-1|CONT-1|ArrivedAtPort|2026-12-19 08:00:00|2026-12-20 08:00:00|2026-12-19 12:00:00||||");
        },
        "reject arrivedAt < departedAt");
    checkThrows<std::invalid_argument>(
        [] {
            (void)ShipmentCodec::deserializeLine(
                "SHP-1|LINE-1|ROUTE-1||BookingIssued|2026-12-19 08:00:00|2026-12-19 09:00:00|||||");
        },
        "reject orphan departedAt on BookingIssued");

    // Cancelled thiếu phí hủy hoặc phí hủy == 0; Completed lại có phí hủy.
    checkThrows<std::invalid_argument>(
        [] {
            (void)ShipmentCodec::deserializeLine(
                "SHP-1|LINE-1|ROUTE-1||Cancelled|2026-12-19 08:00:00||||2026-12-19 09:00:00||");
        },
        "reject Cancelled without cancellationFee");
    checkThrows<std::invalid_argument>(
        [] {
            (void)ShipmentCodec::deserializeLine(
                "SHP-1|LINE-1|ROUTE-1||Cancelled|2026-12-19 08:00:00||||2026-12-19 09:00:00|0|");
        },
        "reject Cancelled with zero cancellationFee");
    checkThrows<std::invalid_argument>(
        [] {
            (void)ShipmentCodec::deserializeLine(
                "SHP-1|LINE-1|ROUTE-1||Completed|2026-12-19 08:00:00|2026-12-19 09:00:00|2026-12-20 09:00:00|2026-12-21 09:00:00||100000|");
        },
        "reject Completed with cancellationFee");

    // Lỗi cấu trúc phụ phí, sai SurchargeType, trùng SurchargeType, recordedAt < createdAt, description toàn khoảng trắng.
    checkThrows<std::runtime_error>(
        [] {
            (void)ShipmentCodec::deserializeLine(
                "SHP-1|LINE-1|ROUTE-1||BookingIssued|2026-12-19 08:00:00||||||THC,100000,2026-12-19 08:00:00");
        },
        "reject SurchargeRecord with 3 sub-fields");
    checkThrows<std::runtime_error>(
        [] {
            (void)ShipmentCodec::deserializeLine(
                "SHP-1|LINE-1|ROUTE-1||BookingIssued|2026-12-19 08:00:00||||||Other,100000,2026-12-19 08:00:00,note");
        },
        "reject invalid SurchargeType");
    checkThrows<std::invalid_argument>(
        [] {
            (void)ShipmentCodec::deserializeLine(
                "SHP-1|LINE-1|ROUTE-1||BookingIssued|2026-12-19 08:00:00||||||"
                "THC,100000,2026-12-19 08:00:00,a;THC,200000,2026-12-19 09:00:00,b");
        },
        "reject duplicate SurchargeType");
    checkThrows<std::invalid_argument>(
        [] {
            (void)ShipmentCodec::deserializeLine(
                "SHP-1|LINE-1|ROUTE-1||BookingIssued|2026-12-19 08:00:00||||||"
                "THC,100000,2026-12-19 07:59:59,early");
        },
        "reject surcharge recordedAt < createdAt");
    checkThrows<std::runtime_error>(
        [] {
            (void)ShipmentCodec::deserializeLine(
                "SHP-1|LINE-1|ROUTE-1||BookingIssued|2026-12-19 08:00:00||||||"
                "THC,100000,2026-12-19 08:00:00,   ");
        },
        "reject blank non-empty description");
    checkThrows<std::runtime_error>(
        [] {
            (void)ShipmentCodec::deserializeLine(
                "SHP-1|LINE-1|ROUTE-1||BookingIssued|2026-12-19 08:00:00||||||"
                "THC,100000,2026-12-19 08:00:00,bad\\q");
        },
        "reject bad escape in surcharge description");

    // Trùng shipmentId & con trỏ null.
    {
        std::istringstream dupIn(
            "SHP-1|LINE-1|ROUTE-1||BookingIssued|2026-12-19 08:00:00||||||\n"
            "SHP-1|LINE-2|ROUTE-2||BookingIssued|2026-12-19 09:00:00||||||\n");
        checkThrows<std::runtime_error>(
            [&] { (void)ShipmentCodec::readAll(dupIn); },
            "readAll rejects duplicate shipmentId");
    }
    {
        std::ostringstream nullOut;
        checkThrows<std::invalid_argument>(
            [&] { ShipmentCodec::writeAll(nullOut, std::vector<const Shipment*>{nullptr}); },
            "writeAll rejects null Shipment pointer");
    }

    // Cancelled có surcharge.recordedAt > cancelledAt phải bị từ chối khi deserialize.
    checkThrows<std::invalid_argument>(
        [] {
            (void)ShipmentCodec::deserializeLine(
                "SHP-1|LINE-1|ROUTE-1||Cancelled|2026-12-19 08:00:00||||2026-12-19 09:00:00|500000|"
                "THC,100000,2026-12-19 09:00:01,late");
        },
        "ShipmentCodec rejects Cancelled surcharge with recordedAt > cancelledAt");

    // Tràn int64 ở cancellationFee / surcharge amount, dòng cuối không có '\n',
    // escape lồng nhau cực đoan, lỗi ostream badbit và lỗi saveToFile không để sót .tmp.
    checkThrows<std::runtime_error>(
        [] {
            (void)ShipmentCodec::deserializeLine(
                "SHP-1|LINE-1|ROUTE-1||Cancelled|2026-12-19 08:00:00||||2026-12-19 09:00:00|9223372036854775808|");
        },
        "ShipmentCodec rejects int64 overflow in cancellationFee");
    {
        const DateTime t0(2026, 12, 19, 8, 0, 0);
        Shipment tricky("SHP-ESC", "LINE-1", "ROUTE-1", t0);
        tricky.addSurcharge(SurchargeRecord(
            SurchargeType::THC,
            Money(1000),
            t0,
            std::string("X\\\\|Y\\\\\\|Z\\\\;W\\\\,Q\\nLit\nReal\\")));
        const std::string line = ShipmentCodec::serializeLine(tricky);
        std::istringstream noNewlineIn(line);
        const std::vector<Shipment> loaded = ShipmentCodec::readAll(noNewlineIn);
        check(loaded.size() == 1 && sameShipment(loaded[0], tricky),
              "ShipmentCodec round-trips nested consecutive backslashes without trailing newline");

        std::ostringstream badOut;
        badOut.setstate(std::ios::badbit);
        checkThrows<std::runtime_error>(
            [&] { ShipmentCodec::writeAll(badOut, std::vector<Shipment>{tricky}); },
            "ShipmentCodec::writeAll rejects badbit ostream");

        TempDirGuard guard("logistics_fcl_shipment_codec_err_test");
        checkThrows<std::runtime_error>(
            [&] { ShipmentCodec::saveToFile(guard.dir, std::vector<Shipment>{tricky}); },
            "ShipmentCodec::saveToFile rejects directory target");
        check(!std::filesystem::exists(std::filesystem::path(guard.dir.string() + ".tmp")),
              "ShipmentCodec::saveToFile leaves no .tmp on failure");
    }
}

} // namespace

int main() {
    testRoundTripAllFiveStatusesAndNestedDelimiters();
    testCorruptedAndInvalidData();

    if (g_failedChecks != 0) {
        std::cerr << "ShipmentCodecTest failed with " << g_failedChecks << " error(s).\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
