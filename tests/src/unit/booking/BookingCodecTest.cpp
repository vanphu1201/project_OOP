#include "infrastructure/persistence/codecs/BookingCodec.h"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using logistics::Booking;
using logistics::BookingCodec;
using logistics::BookingStatus;
using logistics::CargoItem;
using logistics::DateTime;
using logistics::Money;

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

bool sameBooking(const Booking& a, const Booking& b) {
    return a.getBookingId() == b.getBookingId() &&
           a.getCustomerId() == b.getCustomerId() &&
           a.getShippingLineId() == b.getShippingLineId() &&
           a.getRouteId() == b.getRouteId() &&
           a.getBookingDate() == b.getBookingDate() &&
           a.getCutOffTime() == b.getCutOffTime() &&
           a.getStatus() == b.getStatus() &&
           a.getCargoItems() == b.getCargoItems();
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

void testRoundTripNestedDelimitersAndDuplicateCargoItems() {
    const DateTime tBook(2026, 12, 20, 8, 30, 0);
    const DateTime tCut(2026, 12, 22, 17, 0, 0);

    // Thử nghiệm chặt tách đa tầng '|' -> ';' -> ',' với trường lá productName chứa toàn bộ delimiter & backslash.
    Booking issued(
        "BKG-0001",
        "KH-01",
        "LINE-MAERSK",
        "ROUTE-HCM-SGP",
        tBook,
        tCut,
        {
            CargoItem("Gạo ST25|Loại 1;Xuất khẩu,2026\\A\\,B\\;C\\|D\nGhi chú\r2", Money(150000000)),
            CargoItem("Gạo ST25|Loại 1;Xuất khẩu,2026\\A\\,B\\;C\\|D\nGhi chú\r2", Money(150000000)),
            CargoItem("Cà phê Robusta\\", Money(80000000))
        });

    Booking cancelled(
        "BKG-0002",
        "KH-02",
        "LINE-ONE",
        "ROUTE-HP-BUS",
        tBook,
        tCut,
        {CargoItem("Hạt điều", Money(50000000))});
    cancelled.cancel();

    const std::vector<Booking> originals = {issued, cancelled};

    for (const Booking& orig : originals) {
        const std::string line = BookingCodec::serializeLine(orig);
        check(line.find('\n') == std::string::npos && line.find('\r') == std::string::npos,
              "serialized Booking stays single-line");
        const Booking decoded = BookingCodec::deserializeLine(line);
        check(sameBooking(orig, decoded), "Booking single-line round-trip exact");
        check(decoded.calculateTotalCargoValue() == orig.calculateTotalCargoValue(),
              "Booking total cargo value preserved (C-23)");
    }

    // P2-06: Gọi trực tiếp deserializeLine() với '\r' cuối dòng và UTF-8 BOM "\xEF\xBB\xBF".
    {
        const std::string rawLine = BookingCodec::serializeLine(issued);
        check(sameBooking(issued, BookingCodec::deserializeLine(rawLine + "\r")),
              "P2-06: BookingCodec::deserializeLine strips trailing CR");
        check(sameBooking(issued,
                          BookingCodec::deserializeLine(std::string("\xEF\xBB\xBF") + rawLine)),
              "P2-06: BookingCodec::deserializeLine strips UTF-8 BOM prefix");
        check(sameBooking(issued,
                          BookingCodec::deserializeLine(std::string("\xEF\xBB\xBF") + rawLine + "\r")),
              "P2-06: BookingCodec::deserializeLine strips both UTF-8 BOM and trailing CR");
    }

    std::ostringstream out;
    BookingCodec::writeAll(out, originals);
    std::istringstream in(out.str());
    const std::vector<Booking> loaded = BookingCodec::readAll(in);
    check(loaded.size() == 2 && sameBooking(loaded[0], issued) && sameBooking(loaded[1], cancelled),
          "Booking stream round-trip exact");

    // Kiểm tra file persistence + ghi đè nguyên tử + đường dẫn thư mục.
    TempDirGuard guard("logistics_fcl_booking_codec_test");
    const std::filesystem::path filePath = guard.dir / "bookings.dat";
    check(BookingCodec::loadFromFile(filePath).empty(), "missing bookings file returns empty");

    BookingCodec::saveToFile(filePath, originals);
    const std::vector<Booking> disk1 = BookingCodec::loadFromFile(filePath);
    check(disk1.size() == 2 && sameBooking(disk1[0], issued) && sameBooking(disk1[1], cancelled),
          "Booking file round-trip matches");

    BookingCodec::saveToFile(filePath, std::vector<const Booking*>{&cancelled});
    const std::vector<Booking> disk2 = BookingCodec::loadFromFile(filePath);
    check(disk2.size() == 1 && sameBooking(disk2[0], cancelled),
          "Booking atomic overwrite matches");

    checkThrows<std::runtime_error>(
        [&] { (void)BookingCodec::loadFromFile(guard.dir); },
        "loadFromFile rejects directory path");
}

void testCorruptedAndInvalidData() {
    // Sai số cột.
    checkThrows<std::runtime_error>(
        [] {
            (void)BookingCodec::deserializeLine(
                "BKG-01|KH-01|LINE-1|ROUTE-1|2026-12-20 08:00:00|2026-12-21 08:00:00|Issued");
        },
        "reject 7-column Booking line");
    checkThrows<std::runtime_error>(
        [] {
            (void)BookingCodec::deserializeLine(
                "BKG-01|KH-01|LINE-1|ROUTE-1|2026-12-20 08:00:00|2026-12-21 08:00:00|Issued|Rice,100|EXTRA");
        },
        "reject 9-column Booking line");

    // cargoItems rỗng hoặc thiếu/thừa trường con.
    checkThrows<std::runtime_error>(
        [] {
            (void)BookingCodec::deserializeLine(
                "BKG-01|KH-01|LINE-1|ROUTE-1|2026-12-20 08:00:00|2026-12-21 08:00:00|Issued|");
        },
        "reject empty cargoItems");
    checkThrows<std::runtime_error>(
        [] {
            (void)BookingCodec::deserializeLine(
                "BKG-01|KH-01|LINE-1|ROUTE-1|2026-12-20 08:00:00|2026-12-21 08:00:00|Issued|Rice");
        },
        "reject CargoItem missing amount");
    checkThrows<std::runtime_error>(
        [] {
            (void)BookingCodec::deserializeLine(
                "BKG-01|KH-01|LINE-1|ROUTE-1|2026-12-20 08:00:00|2026-12-21 08:00:00|Issued|Rice,100,EXTRA");
        },
        "reject CargoItem with 3 sub-fields");
    checkThrows<std::runtime_error>(
        [] {
            (void)BookingCodec::deserializeLine(
                "BKG-01|KH-01|LINE-1|ROUTE-1|2026-12-20 08:00:00|2026-12-21 08:00:00|Issued|Rice,100;");
        },
        "reject trailing empty CargoItem after ';'");

    // Sai BookingStatus, sai DateTime, cutOffTime <= bookingDate, amount <= 0, amount hỏng.
    checkThrows<std::runtime_error>(
        [] {
            (void)BookingCodec::deserializeLine(
                "BKG-01|KH-01|LINE-1|ROUTE-1|2026-12-20 08:00:00|2026-12-21 08:00:00|Pending|Rice,100");
        },
        "reject invalid BookingStatus");
    checkThrows<std::invalid_argument>(
        [] {
            (void)BookingCodec::deserializeLine(
                "BKG-01|KH-01|LINE-1|ROUTE-1|2026-02-30 08:00:00|2026-12-21 08:00:00|Issued|Rice,100");
        },
        "reject invalid bookingDate");
    checkThrows<std::invalid_argument>(
        [] {
            (void)BookingCodec::deserializeLine(
                "BKG-01|KH-01|LINE-1|ROUTE-1|2026-12-20 08:00:00|2026-12-20 08:00:00|Issued|Rice,100");
        },
        "reject cutOffTime == bookingDate");
    checkThrows<std::invalid_argument>(
        [] {
            (void)BookingCodec::deserializeLine(
                "BKG-01|KH-01|LINE-1|ROUTE-1|2026-12-20 08:00:00|2026-12-21 08:00:00|Issued|Rice,0");
        },
        "reject zero CargoItem amount");
    checkThrows<std::invalid_argument>(
        [] {
            (void)BookingCodec::deserializeLine(
                "BKG-01|KH-01|LINE-1|ROUTE-1|2026-12-20 08:00:00|2026-12-21 08:00:00|Issued|Rice,-500");
        },
        "reject negative CargoItem amount");
    checkThrows<std::runtime_error>(
        [] {
            (void)BookingCodec::deserializeLine(
                "BKG-01|KH-01|LINE-1|ROUTE-1|2026-12-20 08:00:00|2026-12-21 08:00:00|Issued|Rice,12abc");
        },
        "reject malformed integer amount");
    checkThrows<std::runtime_error>(
        [] {
            (void)BookingCodec::deserializeLine(
                "BKG-01|KH-01|LINE-1|ROUTE-1|2026-12-20 08:00:00|2026-12-21 08:00:00|Issued|Bad\\x,100");
        },
        "reject invalid escape in productName");
    checkThrows<std::runtime_error>(
        [] {
            (void)BookingCodec::deserializeLine(
                " BKG-01 |KH-01|LINE-1|ROUTE-1|2026-12-20 08:00:00|2026-12-21 08:00:00|Issued|Rice,100");
        },
        "reject unnormalized bookingId whitespace");

    // Trùng khóa chính bookingId & con trỏ null.
    {
        std::istringstream dupIn(
            "BKG-01|KH-01|LINE-1|ROUTE-1|2026-12-20 08:00:00|2026-12-21 08:00:00|Issued|Rice,100\n"
            "BKG-01|KH-02|LINE-1|ROUTE-1|2026-12-20 08:00:00|2026-12-21 08:00:00|Cancelled|Tea,200\n");
        checkThrows<std::runtime_error>(
            [&] { (void)BookingCodec::readAll(dupIn); },
            "readAll rejects duplicate bookingId");
    }
    {
        std::ostringstream nullOut;
        checkThrows<std::invalid_argument>(
            [&] { BookingCodec::writeAll(nullOut, std::vector<const Booking*>{nullptr}); },
            "writeAll rejects null Booking pointer");
    }

    // Escape lồng nhau với nhiều backslash trước delimiter, dòng cuối không có '\n',
    // tràn int64, lỗi ostream badbit và lỗi saveToFile không để sót .tmp.
    {
        const DateTime tBook(2026, 12, 20, 8, 30, 0);
        const DateTime tCut(2026, 12, 22, 17, 0, 0);
        const Booking tricky(
            "BKG-ESC",
            "KH-01",
            "LINE-1",
            "ROUTE-1",
            tBook,
            tCut,
            {
                CargoItem("A\\|B\\\\|C\\;D\\\\;E\\,F\\\\,G\\nLit\nReal\\", Money(100)),
                CargoItem("\\\\\\|\\\\\\;\\\\\\,", Money(200))
            });
        const std::string line = BookingCodec::serializeLine(tricky);
        std::istringstream noNewlineIn(line);
        const std::vector<Booking> loaded = BookingCodec::readAll(noNewlineIn);
        check(loaded.size() == 1 && sameBooking(loaded[0], tricky),
              "BookingCodec round-trips nested consecutive backslashes without trailing newline");

        std::ostringstream badOut;
        badOut.setstate(std::ios::badbit);
        checkThrows<std::runtime_error>(
            [&] { BookingCodec::writeAll(badOut, std::vector<Booking>{tricky}); },
            "BookingCodec::writeAll rejects badbit ostream");

        TempDirGuard guard("logistics_fcl_booking_codec_err_test");
        checkThrows<std::runtime_error>(
            [&] { BookingCodec::saveToFile(guard.dir, std::vector<Booking>{tricky}); },
            "BookingCodec::saveToFile rejects directory target");
        check(!std::filesystem::exists(std::filesystem::path(guard.dir.string() + ".tmp")),
              "BookingCodec::saveToFile leaves no .tmp on failure");
    }
    checkThrows<std::runtime_error>(
        [] {
            (void)BookingCodec::deserializeLine(
                "BKG-01|KH-01|LINE-1|ROUTE-1|2026-12-20 08:00:00|2026-12-21 08:00:00|Issued|Rice,9223372036854775808");
        },
        "BookingCodec rejects int64 overflow in CargoItem amount");
    checkThrows<std::runtime_error>(
        [] {
            (void)BookingCodec::deserializeLine(
                "BKG-01|KH-01|LINE-1|ROUTE-1|2026-12-20 08:00:00|2026-12-21 08:00:00|Issued|Rice,+100");
        },
        "BookingCodec rejects leading '+' in CargoItem amount");
}

} // namespace

int main() {
    testRoundTripNestedDelimitersAndDuplicateCargoItems();
    testCorruptedAndInvalidData();

    if (g_failedChecks != 0) {
        std::cerr << "BookingCodecTest failed with " << g_failedChecks << " error(s).\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
