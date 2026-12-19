#include "domain/customer/CustomerOperation.h"

#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <type_traits>

namespace {

using logistics::CustomerOperation;
using logistics::CustomerOperationStatus;

static_assert(std::is_copy_constructible_v<CustomerOperation>,
              "CustomerOperation must be copy-constructible");
static_assert(std::is_copy_assignable_v<CustomerOperation>,
              "CustomerOperation must be copy-assignable");
static_assert(std::is_move_constructible_v<CustomerOperation>,
              "CustomerOperation must be move-constructible");
static_assert(std::is_move_assignable_v<CustomerOperation>,
              "CustomerOperation must be move-assignable");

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

void testConstructionAndInvariants() {
    CustomerOperation op("  CUST-001 ", "\tBK-001 ");
    check(op.getCustomerId() == "CUST-001", "customerId trimmed");
    check(op.getBookingId() == "BK-001", "bookingId trimmed");
    check(op.getStatus() == CustomerOperationStatus::InProgress,
          "initial status is InProgress");
    check(!op.getIssuedDebitNoteId().has_value(),
          "initial issuedDebitNoteId is nullopt");
    check(!op.isTerminal(), "initial state is non-terminal");

    checkThrows<std::invalid_argument>(
        [] { CustomerOperation("", "BK-001"); },
        "empty customerId rejected");
    checkThrows<std::invalid_argument>(
        [] { CustomerOperation("   \t", "BK-001"); },
        "blank customerId rejected");
    checkThrows<std::invalid_argument>(
        [] { CustomerOperation("CUST-001", ""); },
        "empty bookingId rejected");
    checkThrows<std::invalid_argument>(
        [] { CustomerOperation("CUST-001", " \n "); },
        "blank bookingId rejected");
    checkThrows<std::invalid_argument>(
        [] { CustomerOperation("CUST 001", "BK-001"); },
        "internal space in customerId rejected");
    checkThrows<std::invalid_argument>(
        [] { CustomerOperation("CUST-001", "BK 001"); },
        "internal space in bookingId rejected");
}

void testCompletePathAndImmutability() {
    CustomerOperation op("CUST-001", "BK-001");

    // Không cho phép truyền debitNoteId rỗng/khoảng trắng (C1-16).
    checkThrows<std::invalid_argument>(
        [&] { op.markCompleted(""); },
        "markCompleted rejects empty debitNoteId");
    checkThrows<std::invalid_argument>(
        [&] { op.markCompleted("   \t"); },
        "markCompleted rejects blank debitNoteId");
    checkThrows<std::invalid_argument>(
        [&] { op.markCompleted("DN 100"); },
        "markCompleted rejects internal space in debitNoteId");
    check(op.getStatus() == CustomerOperationStatus::InProgress,
          "status stays InProgress after rejected markCompleted");
    check(!op.getIssuedDebitNoteId().has_value(),
          "issuedDebitNoteId stays nullopt after rejected markCompleted");

    // Chuyển hợp lệ InProgress -> Completed.
    op.markCompleted("  DN-100 ");
    check(op.getStatus() == CustomerOperationStatus::Completed, "status became Completed");
    check(op.getIssuedDebitNoteId().has_value() && *op.getIssuedDebitNoteId() == "DN-100",
          "issuedDebitNoteId set and trimmed");
    check(op.isTerminal(), "Completed is terminal");

    // C1-17: bất biến hoàn toàn sau khi Completed.
    checkThrows<std::logic_error>(
        [&] { op.markCancelledPendingDebitNote(); },
        "Completed rejects markCancelledPendingDebitNote");
    checkThrows<std::logic_error>(
        [&] { op.markCompleted("DN-999"); },
        "Completed rejects second markCompleted");
    checkThrows<std::logic_error>(
        [&] { op.markCancelled("DN-999"); },
        "Completed rejects markCancelled");
    check(op.getStatus() == CustomerOperationStatus::Completed,
          "status still Completed after rejected transitions");
    check(op.getIssuedDebitNoteId().has_value() && *op.getIssuedDebitNoteId() == "DN-100",
          "issuedDebitNoteId unchanged after rejected transitions");
}

void testCancelPathAndImmutability() {
    CustomerOperation op("CUST-002", "BK-002");

    // C1-14: không được nhảy thẳng InProgress -> Cancelled.
    checkThrows<std::logic_error>(
        [&] { op.markCancelled("DN-200"); },
        "InProgress rejects direct markCancelled");
    check(op.getStatus() == CustomerOperationStatus::InProgress,
          "status stays InProgress after direct markCancelled");
    check(!op.getIssuedDebitNoteId().has_value(),
          "issuedDebitNoteId stays nullopt after direct markCancelled");

    // Bước 1: InProgress -> CancelledPendingDebitNote.
    op.markCancelledPendingDebitNote();
    check(op.getStatus() == CustomerOperationStatus::CancelledPendingDebitNote,
          "status became CancelledPendingDebitNote");
    check(!op.getIssuedDebitNoteId().has_value(),
          "issuedDebitNoteId remains nullopt in CancelledPendingDebitNote");
    check(!op.isTerminal(), "CancelledPendingDebitNote is non-terminal");

    // Các chuyển trạng thái cấm từ CancelledPendingDebitNote.
    checkThrows<std::logic_error>(
        [&] { op.markCancelledPendingDebitNote(); },
        "CancelledPendingDebitNote rejects repeated markCancelledPendingDebitNote");
    checkThrows<std::logic_error>(
        [&] { op.markCompleted("DN-201"); },
        "CancelledPendingDebitNote rejects markCompleted");
    checkThrows<std::invalid_argument>(
        [&] { op.markCancelled(""); },
        "markCancelled rejects empty debitNoteId");
    checkThrows<std::invalid_argument>(
        [&] { op.markCancelled("  \n "); },
        "markCancelled rejects blank debitNoteId");
    checkThrows<std::invalid_argument>(
        [&] { op.markCancelled("DN 202"); },
        "markCancelled rejects internal space in debitNoteId");
    check(op.getStatus() == CustomerOperationStatus::CancelledPendingDebitNote,
          "status stays CancelledPendingDebitNote after rejected calls");
    check(!op.getIssuedDebitNoteId().has_value(),
          "issuedDebitNoteId stays nullopt after rejected calls");

    // Bước 2: CancelledPendingDebitNote -> Cancelled.
    op.markCancelled("DN-202");
    check(op.getStatus() == CustomerOperationStatus::Cancelled, "status became Cancelled");
    check(op.getIssuedDebitNoteId().has_value() && *op.getIssuedDebitNoteId() == "DN-202",
          "issuedDebitNoteId set on Cancelled");
    check(op.isTerminal(), "Cancelled is terminal");

    // C1-17: bất biến hoàn toàn sau khi Cancelled.
    checkThrows<std::logic_error>(
        [&] { op.markCancelledPendingDebitNote(); },
        "Cancelled rejects markCancelledPendingDebitNote");
    checkThrows<std::logic_error>(
        [&] { op.markCompleted("DN-999"); },
        "Cancelled rejects markCompleted");
    checkThrows<std::logic_error>(
        [&] { op.markCancelled("DN-999"); },
        "Cancelled rejects repeated markCancelled");
    check(op.getStatus() == CustomerOperationStatus::Cancelled,
          "status still Cancelled");
    check(op.getIssuedDebitNoteId().has_value() && *op.getIssuedDebitNoteId() == "DN-202",
          "issuedDebitNoteId unchanged on Cancelled");
}

void testEqualityByBookingId() {
    CustomerOperation op1("CUST-001", "BK-100");
    CustomerOperation op2("CUST-999", "BK-100");
    op2.markCancelledPendingDebitNote();
    CustomerOperation op3("CUST-001", "BK-200");

    check(op1 == op2, "operations with same bookingId are equal");
    check(!(op1 != op2), "operator!= consistent for equal operations");
    check(op1 != op3, "operations with different bookingId are not equal");
    check(!(op1 == op3), "operator== consistent for different operations");
}

} // namespace

int main() {
    testConstructionAndInvariants();
    testCompletePathAndImmutability();
    testCancelPathAndImmutability();
    testEqualityByBookingId();

    if (g_failedChecks != 0) {
        std::cerr << "CustomerOperationTest failed with " << g_failedChecks << " error(s).\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
