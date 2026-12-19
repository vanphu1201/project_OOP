#include "domain/customer/CustomerOperationStatus.h"

#include <cstdlib>
#include <iostream>

namespace {

using logistics::CustomerOperationStatus;
using logistics::isTerminalCustomerOperationStatus;
using logistics::isValidCustomerOperationStatus;
using logistics::parseCustomerOperationStatus;
using logistics::toString;

int g_failedChecks = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << '\n';
        ++g_failedChecks;
    }
}

void testClosedSetAndTerminalStates() {
    // C1-12, C1-13: đúng 4 trạng thái hợp lệ.
    check(isValidCustomerOperationStatus(CustomerOperationStatus::InProgress),
          "InProgress is valid");
    check(isValidCustomerOperationStatus(CustomerOperationStatus::Completed),
          "Completed is valid");
    check(isValidCustomerOperationStatus(CustomerOperationStatus::CancelledPendingDebitNote),
          "CancelledPendingDebitNote is valid");
    check(isValidCustomerOperationStatus(CustomerOperationStatus::Cancelled),
          "Cancelled is valid");

    // Giá trị ngoài tập đóng bị từ chối.
    const auto invalidPositive = static_cast<CustomerOperationStatus>(99);
    const auto invalidNegative = static_cast<CustomerOperationStatus>(-1);
    check(!isValidCustomerOperationStatus(invalidPositive), "out-of-range positive invalid");
    check(!isValidCustomerOperationStatus(invalidNegative), "out-of-range negative invalid");
    check(toString(invalidPositive).empty(), "toString empty for invalid enum");

    // Đúng 2 trạng thái kết thúc: Completed và Cancelled.
    check(!isTerminalCustomerOperationStatus(CustomerOperationStatus::InProgress),
          "InProgress is non-terminal");
    check(!isTerminalCustomerOperationStatus(CustomerOperationStatus::CancelledPendingDebitNote),
          "CancelledPendingDebitNote is non-terminal");
    check(isTerminalCustomerOperationStatus(CustomerOperationStatus::Completed),
          "Completed is terminal");
    check(isTerminalCustomerOperationStatus(CustomerOperationStatus::Cancelled),
          "Cancelled is terminal");
    check(!isTerminalCustomerOperationStatus(invalidPositive), "invalid status is non-terminal");
}

void testParseFilterValidation() {
    // Hợp lệ: khớp đúng 4 hằng chuẩn.
    check(parseCustomerOperationStatus("InProgress") == CustomerOperationStatus::InProgress,
          "parse InProgress");
    check(parseCustomerOperationStatus("Completed") == CustomerOperationStatus::Completed,
          "parse Completed");
    check(parseCustomerOperationStatus("CancelledPendingDebitNote") ==
              CustomerOperationStatus::CancelledPendingDebitNote,
          "parse CancelledPendingDebitNote");
    check(parseCustomerOperationStatus("Cancelled") == CustomerOperationStatus::Cancelled,
          "parse Cancelled");

    // Round-trip toString -> parse.
    check(parseCustomerOperationStatus(toString(CustomerOperationStatus::InProgress)) ==
              CustomerOperationStatus::InProgress,
          "round-trip InProgress");
    check(parseCustomerOperationStatus(toString(CustomerOperationStatus::Completed)) ==
              CustomerOperationStatus::Completed,
          "round-trip Completed");
    check(parseCustomerOperationStatus(
              toString(CustomerOperationStatus::CancelledPendingDebitNote)) ==
              CustomerOperationStatus::CancelledPendingDebitNote,
          "round-trip CancelledPendingDebitNote");
    check(parseCustomerOperationStatus(toString(CustomerOperationStatus::Cancelled)) ==
              CustomerOperationStatus::Cancelled,
          "round-trip Cancelled");

    // EC1-13: từ chối mọi giá trị ngoài 4 hằng hợp lệ (kể cả trạng thái của Shipment).
    check(!parseCustomerOperationStatus("").has_value(), "reject empty string");
    check(!parseCustomerOperationStatus("   ").has_value(), "reject whitespace");
    check(!parseCustomerOperationStatus("inprogress").has_value(), "reject wrong case");
    check(!parseCustomerOperationStatus(" InProgress ").has_value(), "reject padded string");
    check(!parseCustomerOperationStatus("BookingIssued").has_value(),
          "reject Shipment status BookingIssued");
    check(!parseCustomerOperationStatus("InTransit").has_value(),
          "reject Shipment status InTransit");
    check(!parseCustomerOperationStatus("ArrivedAtPort").has_value(),
          "reject Shipment status ArrivedAtPort");
    check(!parseCustomerOperationStatus("Unknown").has_value(), "reject unknown status");
}

} // namespace

int main() {
    testClosedSetAndTerminalStates();
    testParseFilterValidation();

    if (g_failedChecks != 0) {
        std::cerr << "CustomerOperationStatusTest failed with " << g_failedChecks
                  << " error(s).\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
