#include "domain/booking/Booking.h"

#include <cstdlib>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <type_traits>
#include <vector>

namespace {

using logistics::Booking;
using logistics::BookingStatus;
using logistics::CargoItem;
using logistics::DateTime;
using logistics::Money;

static_assert(std::is_copy_constructible_v<Booking>, "Booking must be copy-constructible");
static_assert(std::is_copy_assignable_v<Booking>, "Booking must be copy-assignable");
static_assert(std::is_move_constructible_v<Booking>, "Booking must be move-constructible");
static_assert(std::is_move_assignable_v<Booking>, "Booking must be move-assignable");
static_assert(
    std::is_const_v<std::remove_reference_t<decltype(std::declval<const Booking&>().getCargoItems())>>,
    "getCargoItems() must return const reference");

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

Booking makeSampleBooking(const std::string& id = "BK-001") {
    DateTime bookingDate(2026, 12, 19, 10, 0, 0);
    DateTime cutOffTime(2026, 12, 22, 17, 0, 0);
    std::vector<CargoItem> items = {
        CargoItem("Textile", Money(500000)),
        CargoItem("Footwear", Money(300000))
    };
    return Booking(id, "CUST-001", "LINE-MAERSK", "ROUTE-HCM-SGP",
                   bookingDate, cutOffTime, items);
}

void testValidConstructionAndTrimming() {
    DateTime bookingDate(2026, 12, 19, 10, 0, 0);
    // Biên hợp lệ nhỏ nhất: cutOffTime lớn hơn bookingDate đúng 1 giây (EC-1).
    DateTime cutOffTime(2026, 12, 19, 10, 0, 1);
    std::vector<CargoItem> items = {
        CargoItem("Electronics", Money(1000))
    };

    Booking booking("  BK-100 \t", "\nCUST-010 ", " LINE-ONE ", " ROUTE-01  ",
                    bookingDate, cutOffTime, items);

    check(booking.getBookingId() == "BK-100", "bookingId trimmed");
    check(booking.getCustomerId() == "CUST-010", "customerId trimmed");
    check(booking.getShippingLineId() == "LINE-ONE", "shippingLineId trimmed");
    check(booking.getRouteId() == "ROUTE-01", "routeId trimmed");
    check(booking.getBookingDate() == bookingDate, "bookingDate matches");
    check(booking.getCutOffTime() == cutOffTime, "cutOffTime matches");
    check(booking.getCargoItems().size() == 1, "cargoItems size matches");
    check(booking.getCargoItems()[0] == CargoItem("Electronics", Money(1000)),
          "cargoItems content matches");
    check(booking.getStatus() == BookingStatus::Issued, "initial status is Issued");

    // Sửa vector nguồn bên ngoài không ảnh hưởng cargoItems nội bộ của Booking.
    items.emplace_back("Tamper", Money(999));
    check(booking.getCargoItems().size() == 1, "internal cargoItems unaffected by external vector");
}

void testInvalidIdentifiersAndCargoItems() {
    DateTime bookingDate(2026, 12, 19, 10, 0, 0);
    DateTime cutOffTime(2026, 12, 20, 10, 0, 0);
    std::vector<CargoItem> items = {CargoItem("Furniture", Money(2000))};
    std::vector<CargoItem> emptyItems;

    // C-05, C-07: các định danh rỗng hoặc chỉ chứa khoảng trắng đều bị từ chối.
    checkThrows<std::invalid_argument>(
        [&] { Booking("", "CUST-001", "LINE-01", "ROUTE-01", bookingDate, cutOffTime, items); },
        "empty bookingId rejected");
    checkThrows<std::invalid_argument>(
        [&] { Booking("  \t ", "CUST-001", "LINE-01", "ROUTE-01", bookingDate, cutOffTime, items); },
        "blank bookingId rejected");
    checkThrows<std::invalid_argument>(
        [&] { Booking("BK-001", "", "LINE-01", "ROUTE-01", bookingDate, cutOffTime, items); },
        "empty customerId rejected");
    checkThrows<std::invalid_argument>(
        [&] { Booking("BK-001", " \n\r ", "LINE-01", "ROUTE-01", bookingDate, cutOffTime, items); },
        "blank customerId rejected");
    checkThrows<std::invalid_argument>(
        [&] { Booking("BK-001", "CUST-001", "", "ROUTE-01", bookingDate, cutOffTime, items); },
        "empty shippingLineId rejected");
    checkThrows<std::invalid_argument>(
        [&] { Booking("BK-001", "CUST-001", " \t ", "ROUTE-01", bookingDate, cutOffTime, items); },
        "blank shippingLineId rejected");
    checkThrows<std::invalid_argument>(
        [&] { Booking("BK-001", "CUST-001", "LINE-01", "", bookingDate, cutOffTime, items); },
        "empty routeId rejected");
    checkThrows<std::invalid_argument>(
        [&] { Booking("BK-001", "CUST-001", "LINE-01", "   ", bookingDate, cutOffTime, items); },
        "blank routeId rejected");
    checkThrows<std::invalid_argument>(
        [&] { Booking("BK 001", "CUST-001", "LINE-01", "ROUTE-01", bookingDate, cutOffTime, items); },
        "internal space in bookingId rejected");
    checkThrows<std::invalid_argument>(
        [&] { Booking("BK-001", "CUST 001", "LINE-01", "ROUTE-01", bookingDate, cutOffTime, items); },
        "internal space in customerId rejected");
    checkThrows<std::invalid_argument>(
        [&] { Booking("BK-001", "CUST-001", "LINE\t01", "ROUTE-01", bookingDate, cutOffTime, items); },
        "internal whitespace in shippingLineId rejected");
    checkThrows<std::invalid_argument>(
        [&] { Booking("BK-001", "CUST-001", "LINE-01", "ROUTE 01", bookingDate, cutOffTime, items); },
        "internal space in routeId rejected");

    // C-06: cargoItems phải có ít nhất 1 phần tử.
    checkThrows<std::invalid_argument>(
        [&] { Booking("BK-001", "CUST-001", "LINE-01", "ROUTE-01", bookingDate, cutOffTime, emptyItems); },
        "empty cargoItems rejected");
}

void testCutOffTimeBoundaries() {
    DateTime bookingDate(2026, 12, 19, 10, 0, 0);
    std::vector<CargoItem> items = {CargoItem("Seafood", Money(5000))};

    // EC-1: cutOffTime == bookingDate -> từ chối.
    checkThrows<std::invalid_argument>(
        [&] { Booking("BK-001", "CUST-001", "LINE-01", "ROUTE-01", bookingDate, bookingDate, items); },
        "cutOffTime equal to bookingDate rejected");

    // EC-1: cutOffTime < bookingDate (lệch 1 giây) -> từ chối.
    DateTime oneSecondBefore(2026, 12, 19, 9, 59, 59);
    checkThrows<std::invalid_argument>(
        [&] { Booking("BK-001", "CUST-001", "LINE-01", "ROUTE-01", bookingDate, oneSecondBefore, items); },
        "cutOffTime before bookingDate rejected");

    // EC-1: kiểm tra DateTime không hợp lệ (ví dụ ngày 29/02 năm không nhuận).
    checkThrows<std::invalid_argument>(
        [] { DateTime invalid(2026, 2, 29, 0, 0, 0); (void)invalid; },
        "invalid non-leap Feb 29 rejected");
    DateTime leapDay(2024, 2, 29, 23, 59, 59);
    DateTime nextDay(2024, 3, 1, 0, 0, 0);
    Booking leapBooking("BK-LEAP", "CUST-001", "LINE-01", "ROUTE-01", leapDay, nextDay, items);
    check(leapBooking.getCutOffTime() > leapBooking.getBookingDate(), "leap day boundary accepted");
}

void testCalculateTotalCargoValue() {
    DateTime bookingDate(2026, 12, 19, 8, 0, 0);
    DateTime cutOffTime(2026, 12, 20, 8, 0, 0);

    // 1 dòng hàng.
    Booking single("BK-S", "CUST-001", "LINE-01", "ROUTE-01",
                   bookingDate, cutOffTime,
                   {CargoItem("Machine Part", Money(123456))});
    check(single.calculateTotalCargoValue() == Money(123456), "single item total matches");

    // C-23: nhiều dòng hàng kể cả trùng tên và trùng số tiền đều cộng độc lập.
    std::vector<CargoItem> duplicates = {
        CargoItem("Rice", Money(100000)),
        CargoItem("Rice", Money(100000)),
        CargoItem("Rice", Money(250000)),
        CargoItem("Sugar", Money(100000))
    };
    Booking multi("BK-M", "CUST-001", "LINE-01", "ROUTE-01",
                  bookingDate, cutOffTime, duplicates);
    check(multi.calculateTotalCargoValue() == Money(550000),
          "duplicate names and amounts summed independently");

    // Kiểm tra chống tràn số khi cộng dồn Money lớn.
    const long long maxVal = std::numeric_limits<long long>::max();
    Booking overflowBooking("BK-OVF", "CUST-001", "LINE-01", "ROUTE-01",
                            bookingDate, cutOffTime,
                            {CargoItem("A", Money(maxVal)), CargoItem("B", Money(1))});
    checkThrows<std::overflow_error>(
        [&] { (void)overflowBooking.calculateTotalCargoValue(); },
        "Money addition overflow throws std::overflow_error");
}

void testCancelAndRepeatedCancelSafety() {
    Booking booking = makeSampleBooking("BK-CANCEL");
    const std::string origId = booking.getBookingId();
    const std::string origCustomer = booking.getCustomerId();
    const std::string origLine = booking.getShippingLineId();
    const std::string origRoute = booking.getRouteId();
    const DateTime origBookingDate = booking.getBookingDate();
    const DateTime origCutOff = booking.getCutOffTime();
    const Money origTotal = booking.calculateTotalCargoValue();

    check(booking.getStatus() == BookingStatus::Issued, "starts as Issued");

    booking.cancel();
    check(booking.getStatus() == BookingStatus::Cancelled, "status transitions to Cancelled");

    // EC-4: gọi cancel() lặp lại phải từ chối an toàn và giữ nguyên toàn bộ trạng thái/dữ liệu.
    checkThrows<std::logic_error>(
        [&] { booking.cancel(); },
        "repeated cancel rejected");
    check(booking.getStatus() == BookingStatus::Cancelled, "status remains Cancelled");
    check(booking.getBookingId() == origId, "bookingId unchanged after repeated cancel");
    check(booking.getCustomerId() == origCustomer, "customerId unchanged after repeated cancel");
    check(booking.getShippingLineId() == origLine, "shippingLineId unchanged after repeated cancel");
    check(booking.getRouteId() == origRoute, "routeId unchanged after repeated cancel");
    check(booking.getBookingDate() == origBookingDate, "bookingDate unchanged after repeated cancel");
    check(booking.getCutOffTime() == origCutOff, "cutOffTime unchanged after repeated cancel");
    check(booking.calculateTotalCargoValue() == origTotal, "cargo total unchanged after repeated cancel");
}

void testEqualityByBookingId() {
    DateTime bookingDate(2026, 12, 19, 10, 0, 0);
    DateTime cutOffTime(2026, 12, 22, 17, 0, 0);
    Booking b1("BK-200", "CUST-001", "LINE-01", "ROUTE-01",
               bookingDate, cutOffTime, {CargoItem("Item A", Money(100))});
    Booking b2("BK-200", "CUST-999", "LINE-99", "ROUTE-99",
               bookingDate, cutOffTime, {CargoItem("Item B", Money(999))});
    b2.cancel();
    Booking b3("BK-300", "CUST-001", "LINE-01", "ROUTE-01",
               bookingDate, cutOffTime, {CargoItem("Item A", Money(100))});

    check(b1 == b2, "bookings with same bookingId are equal");
    check(!(b1 != b2), "operator!= consistent for equal bookings");
    check(b1 != b3, "bookings with different bookingId are not equal");
    check(!(b1 == b3), "operator== consistent for different bookings");
}

} // namespace

int main() {
    testValidConstructionAndTrimming();
    testInvalidIdentifiersAndCargoItems();
    testCutOffTimeBoundaries();
    testCalculateTotalCargoValue();
    testCancelAndRepeatedCancelSafety();
    testEqualityByBookingId();

    if (g_failedChecks != 0) {
        std::cerr << "BookingTest failed with " << g_failedChecks << " error(s).\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
