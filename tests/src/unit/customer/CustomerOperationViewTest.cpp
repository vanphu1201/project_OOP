#include "domain/customer/CustomerOperationView.h"

#include <cstdlib>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using logistics::CargoItem;
using logistics::CustomerOperationStatus;
using logistics::CustomerOperationView;
using logistics::DateTime;
using logistics::Money;
using logistics::ShipmentStatus;

static_assert(std::is_copy_constructible_v<CustomerOperationView>,
              "CustomerOperationView must be copy-constructible");
static_assert(std::is_copy_assignable_v<CustomerOperationView>,
              "CustomerOperationView must be copy-assignable");
static_assert(std::is_move_constructible_v<CustomerOperationView>,
              "CustomerOperationView must be move-constructible");
static_assert(std::is_move_assignable_v<CustomerOperationView>,
              "CustomerOperationView must be move-assignable");
static_assert(
    std::is_const_v<std::remove_reference_t<
        decltype(std::declval<const CustomerOperationView&>().getCargoItems())>>,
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

std::vector<CargoItem> sampleCargo() {
    return {CargoItem("Textile", Money(500000)), CargoItem("Footwear", Money(300000))};
}

void testValidCombinationsAndDeepCopy() {
    const DateTime date(2026, 12, 19, 10, 0, 0);
    std::vector<CargoItem> items = sampleCargo();

    // 1. InProgress hợp lệ với BookingIssued, InTransit, ArrivedAtPort, và Completed (chưa có DebitNote).
    CustomerOperationView vBooking("  BK-001 \t", date, items, ShipmentStatus::BookingIssued,
                                   CustomerOperationStatus::InProgress);
    check(vBooking.getBookingId() == "BK-001", "bookingId trimmed");
    check(vBooking.getBookingDate() == date, "bookingDate matches");
    check(vBooking.getCargoItems().size() == 2, "cargoItems size matches");
    check(vBooking.getShipmentStatus() == ShipmentStatus::BookingIssued,
          "BookingIssued shipmentStatus matches");
    check(vBooking.getOperationStatus() == CustomerOperationStatus::InProgress,
          "InProgress operationStatus matches");
    check(!vBooking.getIssuedDebitNoteId().has_value(), "InProgress issuedDebitNoteId nullopt");

    // Sửa vector nguồn bên ngoài không ảnh hưởng bản sao bên trong View (C1-23).
    items.emplace_back("Tamper", Money(999));
    check(vBooking.getCargoItems().size() == 2,
          "internal cargoItems isolated from source vector mutation");

    CustomerOperationView vInTransit("BK-002", date, sampleCargo(), ShipmentStatus::InTransit,
                                     CustomerOperationStatus::InProgress, std::nullopt);
    check(vInTransit.getShipmentStatus() == ShipmentStatus::InTransit, "InProgress + InTransit valid");

    CustomerOperationView vArrived("BK-003", date, sampleCargo(), ShipmentStatus::ArrivedAtPort,
                                   CustomerOperationStatus::InProgress, std::nullopt);
    check(vArrived.getShipmentStatus() == ShipmentStatus::ArrivedAtPort,
          "InProgress + ArrivedAtPort valid");

    // EC1-8/EC1-9: Shipment đã Completed nhưng DebitNote chưa phát hành -> Operation vẫn InProgress.
    CustomerOperationView vCompletedPendingDn("BK-004", date, sampleCargo(),
                                              ShipmentStatus::Completed,
                                              CustomerOperationStatus::InProgress, std::nullopt);
    check(vCompletedPendingDn.getShipmentStatus() == ShipmentStatus::Completed,
          "InProgress + Completed without DebitNote valid");

    // 2. CancelledPendingDebitNote <=> Cancelled & không có issuedDebitNoteId.
    CustomerOperationView vCancelPending("BK-005", date, sampleCargo(), ShipmentStatus::Cancelled,
                                         CustomerOperationStatus::CancelledPendingDebitNote,
                                         std::nullopt);
    check(vCancelPending.getOperationStatus() == CustomerOperationStatus::CancelledPendingDebitNote,
          "CancelledPendingDebitNote + Cancelled valid");
    check(!vCancelPending.getIssuedDebitNoteId().has_value(),
          "CancelledPendingDebitNote issuedDebitNoteId nullopt");

    // 3. Completed <=> Completed & có issuedDebitNoteId (được trim).
    CustomerOperationView vCompleted("BK-006", date, sampleCargo(), ShipmentStatus::Completed,
                                     CustomerOperationStatus::Completed,
                                     std::optional<std::string>("  DN-100 \t"));
    check(vCompleted.getOperationStatus() == CustomerOperationStatus::Completed, "Completed valid");
    check(vCompleted.getIssuedDebitNoteId().has_value() &&
              *vCompleted.getIssuedDebitNoteId() == "DN-100",
          "Completed issuedDebitNoteId trimmed");

    // 4. Cancelled <=> Cancelled & có issuedDebitNoteId (được trim).
    CustomerOperationView vCancelled("BK-007", date, sampleCargo(), ShipmentStatus::Cancelled,
                                     CustomerOperationStatus::Cancelled,
                                     std::optional<std::string>("\nDN-200 "));
    check(vCancelled.getOperationStatus() == CustomerOperationStatus::Cancelled, "Cancelled valid");
    check(vCancelled.getIssuedDebitNoteId().has_value() &&
              *vCancelled.getIssuedDebitNoteId() == "DN-200",
          "Cancelled issuedDebitNoteId trimmed");
}

void testInvalidFieldsAndCrossConsistency() {
    const DateTime date(2026, 12, 19, 10, 0, 0);
    const std::vector<CargoItem> items = sampleCargo();
    const std::vector<CargoItem> emptyItems;

    // bookingId sai định dạng.
    checkThrows<std::invalid_argument>(
        [&] {
            CustomerOperationView("", date, items, ShipmentStatus::BookingIssued,
                                  CustomerOperationStatus::InProgress);
        },
        "empty bookingId rejected");
    checkThrows<std::invalid_argument>(
        [&] {
            CustomerOperationView("  \t ", date, items, ShipmentStatus::BookingIssued,
                                  CustomerOperationStatus::InProgress);
        },
        "blank bookingId rejected");
    checkThrows<std::invalid_argument>(
        [&] {
            CustomerOperationView("BK 001", date, items, ShipmentStatus::BookingIssued,
                                  CustomerOperationStatus::InProgress);
        },
        "internal whitespace in bookingId rejected");

    // cargoItems rỗng.
    checkThrows<std::invalid_argument>(
        [&] {
            CustomerOperationView("BK-001", date, emptyItems, ShipmentStatus::BookingIssued,
                                  CustomerOperationStatus::InProgress);
        },
        "empty cargoItems rejected");

    // Enum ngoài dải.
    checkThrows<std::invalid_argument>(
        [&] {
            CustomerOperationView("BK-001", date, items, static_cast<ShipmentStatus>(99),
                                  CustomerOperationStatus::InProgress);
        },
        "invalid ShipmentStatus rejected");
    checkThrows<std::invalid_argument>(
        [&] {
            CustomerOperationView("BK-001", date, items, ShipmentStatus::BookingIssued,
                                  static_cast<CustomerOperationStatus>(99));
        },
        "invalid CustomerOperationStatus rejected");

    // issuedDebitNoteId rỗng / khoảng trắng khi có giá trị.
    checkThrows<std::invalid_argument>(
        [&] {
            CustomerOperationView("BK-001", date, items, ShipmentStatus::Completed,
                                  CustomerOperationStatus::Completed, std::optional<std::string>(""));
        },
        "empty issuedDebitNoteId string rejected");
    checkThrows<std::invalid_argument>(
        [&] {
            CustomerOperationView("BK-001", date, items, ShipmentStatus::Completed,
                                  CustomerOperationStatus::Completed,
                                  std::optional<std::string>("   \t "));
        },
        "blank issuedDebitNoteId string rejected");
    checkThrows<std::invalid_argument>(
        [&] {
            CustomerOperationView("BK-001", date, items, ShipmentStatus::Completed,
                                  CustomerOperationStatus::Completed,
                                  std::optional<std::string>("DN 100"));
        },
        "internal whitespace in issuedDebitNoteId rejected");
    checkThrows<std::invalid_argument>(
        [&] {
            CustomerOperationView("BK-001", date, items, ShipmentStatus::BookingIssued,
                                  CustomerOperationStatus::InProgress,
                                  std::optional<std::string>("   "));
        },
        "blank issuedDebitNoteId on InProgress rejected");

    // Vi phạm nhất quán chéo cho InProgress.
    checkThrows<std::invalid_argument>(
        [&] {
            CustomerOperationView("BK-001", date, items, ShipmentStatus::Cancelled,
                                  CustomerOperationStatus::InProgress, std::nullopt);
        },
        "InProgress + Cancelled ShipmentStatus rejected");
    checkThrows<std::invalid_argument>(
        [&] {
            CustomerOperationView("BK-001", date, items, ShipmentStatus::Completed,
                                  CustomerOperationStatus::InProgress,
                                  std::optional<std::string>("DN-100"));
        },
        "InProgress + non-empty issuedDebitNoteId rejected");

    // Vi phạm nhất quán chéo cho CancelledPendingDebitNote.
    checkThrows<std::invalid_argument>(
        [&] {
            CustomerOperationView("BK-001", date, items, ShipmentStatus::BookingIssued,
                                  CustomerOperationStatus::CancelledPendingDebitNote, std::nullopt);
        },
        "CancelledPendingDebitNote + non-Cancelled ShipmentStatus rejected");
    checkThrows<std::invalid_argument>(
        [&] {
            CustomerOperationView("BK-001", date, items, ShipmentStatus::Cancelled,
                                  CustomerOperationStatus::CancelledPendingDebitNote,
                                  std::optional<std::string>("DN-100"));
        },
        "CancelledPendingDebitNote + non-empty issuedDebitNoteId rejected");

    // Vi phạm nhất quán chéo cho Completed.
    checkThrows<std::invalid_argument>(
        [&] {
            CustomerOperationView("BK-001", date, items, ShipmentStatus::Completed,
                                  CustomerOperationStatus::Completed, std::nullopt);
        },
        "Completed + missing issuedDebitNoteId rejected");
    checkThrows<std::invalid_argument>(
        [&] {
            CustomerOperationView("BK-001", date, items, ShipmentStatus::ArrivedAtPort,
                                  CustomerOperationStatus::Completed,
                                  std::optional<std::string>("DN-100"));
        },
        "Completed + ArrivedAtPort ShipmentStatus rejected");
    checkThrows<std::invalid_argument>(
        [&] {
            CustomerOperationView("BK-001", date, items, ShipmentStatus::Cancelled,
                                  CustomerOperationStatus::Completed,
                                  std::optional<std::string>("DN-100"));
        },
        "Completed + Cancelled ShipmentStatus rejected");

    // Vi phạm nhất quán chéo cho Cancelled.
    checkThrows<std::invalid_argument>(
        [&] {
            CustomerOperationView("BK-001", date, items, ShipmentStatus::Cancelled,
                                  CustomerOperationStatus::Cancelled, std::nullopt);
        },
        "Cancelled + missing issuedDebitNoteId rejected");
    checkThrows<std::invalid_argument>(
        [&] {
            CustomerOperationView("BK-001", date, items, ShipmentStatus::Completed,
                                  CustomerOperationStatus::Cancelled,
                                  std::optional<std::string>("DN-200"));
        },
        "Cancelled + Completed ShipmentStatus rejected");
}

void testValueEqualityAndCopyMove() {
    const DateTime d1(2026, 12, 19, 10, 0, 0);
    const DateTime d2(2026, 12, 20, 10, 0, 0);
    const std::vector<CargoItem> c1 = {CargoItem("Rice", Money(100000))};
    const std::vector<CargoItem> c2 = {CargoItem("Coffee", Money(200000))};

    CustomerOperationView base("BK-100", d1, c1, ShipmentStatus::Completed,
                               CustomerOperationStatus::Completed,
                               std::optional<std::string>("DN-100"));
    CustomerOperationView same("  BK-100 ", d1, c1, ShipmentStatus::Completed,
                               CustomerOperationStatus::Completed,
                               std::optional<std::string>("  DN-100  "));
    CustomerOperationView diffId("BK-200", d1, c1, ShipmentStatus::Completed,
                                 CustomerOperationStatus::Completed,
                                 std::optional<std::string>("DN-100"));
    CustomerOperationView diffDate("BK-100", d2, c1, ShipmentStatus::Completed,
                                   CustomerOperationStatus::Completed,
                                   std::optional<std::string>("DN-100"));
    CustomerOperationView diffCargo("BK-100", d1, c2, ShipmentStatus::Completed,
                                    CustomerOperationStatus::Completed,
                                    std::optional<std::string>("DN-100"));
    CustomerOperationView diffStatuses("BK-100", d1, c1, ShipmentStatus::Cancelled,
                                       CustomerOperationStatus::Cancelled,
                                       std::optional<std::string>("DN-100"));
    CustomerOperationView diffDebitNote("BK-100", d1, c1, ShipmentStatus::Completed,
                                        CustomerOperationStatus::Completed,
                                        std::optional<std::string>("DN-999"));
    CustomerOperationView inProgressA("BK-100", d1, c1, ShipmentStatus::BookingIssued,
                                      CustomerOperationStatus::InProgress);
    CustomerOperationView inProgressB("BK-100", d1, c1, ShipmentStatus::InTransit,
                                      CustomerOperationStatus::InProgress);

    check(base == same, "equal views match after trim");
    check(!(base != same), "operator!= consistent for equal views");
    check(base != diffId, "different bookingId not equal");
    check(base != diffDate, "different bookingDate not equal");
    check(base != diffCargo, "different cargoItems not equal");
    check(base != diffStatuses, "different status pair not equal");
    check(base != diffDebitNote, "different issuedDebitNoteId not equal");
    check(inProgressA != inProgressB, "different shipmentStatus under InProgress not equal");

    CustomerOperationView copied = base;
    check(copied == base, "copy equals original");
    CustomerOperationView moved = std::move(copied);
    check(moved == base, "move equals original");
}

} // namespace

int main() {
    testValidCombinationsAndDeepCopy();
    testInvalidFieldsAndCrossConsistency();
    testValueEqualityAndCopyMove();

    if (g_failedChecks != 0) {
        std::cerr << "CustomerOperationViewTest failed with " << g_failedChecks << " error(s).\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
