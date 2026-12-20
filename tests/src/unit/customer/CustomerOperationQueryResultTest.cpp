#include "domain/customer/CustomerOperationQueryResult.h"
#include "domain/customer/CustomerOperationQueryStatus.h"

#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using logistics::CargoItem;
using logistics::Customer;
using logistics::CustomerOperationQueryResult;
using logistics::CustomerOperationQueryStatus;
using logistics::CustomerOperationStatus;
using logistics::CustomerOperationView;
using logistics::DateTime;
using logistics::Money;
using logistics::ShipmentStatus;
using logistics::isValidCustomerOperationQueryStatus;
using logistics::toString;

static_assert(!std::is_default_constructible_v<CustomerOperationQueryResult>,
              "CustomerOperationQueryResult constructor must be private");
static_assert(std::is_copy_constructible_v<CustomerOperationQueryResult>,
              "CustomerOperationQueryResult must be copy-constructible");
static_assert(std::is_copy_assignable_v<CustomerOperationQueryResult>,
              "CustomerOperationQueryResult must be copy-assignable");
static_assert(std::is_move_constructible_v<CustomerOperationQueryResult>,
              "CustomerOperationQueryResult must be move-constructible");
static_assert(std::is_move_assignable_v<CustomerOperationQueryResult>,
              "CustomerOperationQueryResult must be move-assignable");
static_assert(
    std::is_const_v<std::remove_reference_t<
        decltype(std::declval<const CustomerOperationQueryResult&>().getOperations())>>,
    "getOperations() must return const reference");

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

Customer sampleCustomer() {
    return Customer("CUST-001", "Nguyen Van A", "0912345678");
}

CustomerOperationView sampleView(const std::string& bookingId = "BK-001") {
    return CustomerOperationView(bookingId,
                                 DateTime(2026, 12, 19, 10, 0, 0),
                                 {CargoItem("Rice", Money(100000))},
                                 ShipmentStatus::BookingIssued,
                                 CustomerOperationStatus::InProgress);
}

void testQueryStatusEnum() {
    check(isValidCustomerOperationQueryStatus(CustomerOperationQueryStatus::Found), "Found valid");
    check(isValidCustomerOperationQueryStatus(CustomerOperationQueryStatus::EmptyOperations),
          "EmptyOperations valid");
    check(isValidCustomerOperationQueryStatus(CustomerOperationQueryStatus::CustomerNotFound),
          "CustomerNotFound valid");
    check(isValidCustomerOperationQueryStatus(CustomerOperationQueryStatus::InvalidFilterStatus),
          "InvalidFilterStatus valid");
    check(isValidCustomerOperationQueryStatus(CustomerOperationQueryStatus::DataInconsistency),
          "DataInconsistency valid");
    check(isValidCustomerOperationQueryStatus(CustomerOperationQueryStatus::Unauthorized),
          "Unauthorized valid");

    check(toString(CustomerOperationQueryStatus::Found) == "Found", "Found string");
    check(toString(CustomerOperationQueryStatus::EmptyOperations) == "EmptyOperations",
          "EmptyOperations string");
    check(toString(CustomerOperationQueryStatus::CustomerNotFound) == "CustomerNotFound",
          "CustomerNotFound string");
    check(toString(CustomerOperationQueryStatus::InvalidFilterStatus) == "InvalidFilterStatus",
          "InvalidFilterStatus string");
    check(toString(CustomerOperationQueryStatus::DataInconsistency) == "DataInconsistency",
          "DataInconsistency string");
    check(toString(CustomerOperationQueryStatus::Unauthorized) == "Unauthorized",
          "Unauthorized string");

    const auto invalidStatus = static_cast<CustomerOperationQueryStatus>(99);
    check(!isValidCustomerOperationQueryStatus(invalidStatus), "out-of-range status invalid");
    check(toString(invalidStatus).empty(), "out-of-range status toString empty");
}

void testFoundBranch() {
    std::vector<CustomerOperationView> ops = {sampleView("BK-001"), sampleView("BK-002")};
    CustomerOperationQueryResult res = CustomerOperationQueryResult::found(sampleCustomer(), ops);

    check(res.getStatus() == CustomerOperationQueryStatus::Found, "status is Found");
    check(res.getCustomerProfile().has_value() &&
              res.getCustomerProfile()->getCustomerId() == "CUST-001",
          "found has customerProfile");
    check(res.getOperations().size() == 2, "found has 2 operations");
    check(!res.getMessage().has_value(), "found has no message");

    // Sửa vector nguồn bên ngoài không làm đổi operations nội bộ.
    ops.push_back(sampleView("BK-999"));
    check(res.getOperations().size() == 2, "found operations isolated from source vector");

    // Từ chối found với operations rỗng.
    std::vector<CustomerOperationView> emptyOps;
    checkThrows<std::invalid_argument>(
        [&] { (void)CustomerOperationQueryResult::found(sampleCustomer(), emptyOps); },
        "found rejects empty operations");
}

void testEmptyOperationsVsCustomerNotFound() {
    // EC1-14: emptyOperations có customerProfile, operations rỗng, có thông báo đã trim.
    CustomerOperationQueryResult emptyRes =
        CustomerOperationQueryResult::emptyOperations(sampleCustomer(), "  No operations yet \t");
    check(emptyRes.getStatus() == CustomerOperationQueryStatus::EmptyOperations,
          "status is EmptyOperations");
    check(emptyRes.getCustomerProfile().has_value() &&
              emptyRes.getCustomerProfile()->getCustomerId() == "CUST-001",
          "emptyOperations preserves customerProfile");
    check(emptyRes.getOperations().empty(), "emptyOperations has empty operations");
    check(emptyRes.getMessage().has_value() && *emptyRes.getMessage() == "No operations yet",
          "emptyOperations message trimmed");

    // customerNotFound không có customerProfile, operations rỗng, có lý do.
    CustomerOperationQueryResult notFoundRes =
        CustomerOperationQueryResult::customerNotFound("  Customer CUST-999 not found  ");
    check(notFoundRes.getStatus() == CustomerOperationQueryStatus::CustomerNotFound,
          "status is CustomerNotFound");
    check(!notFoundRes.getCustomerProfile().has_value(),
          "customerNotFound has no customerProfile");
    check(notFoundRes.getOperations().empty(), "customerNotFound has empty operations");
    check(notFoundRes.getMessage().has_value() &&
              *notFoundRes.getMessage() == "Customer CUST-999 not found",
          "customerNotFound reason trimmed");

    // Hai nhánh phân biệt hoàn toàn.
    check(emptyRes != notFoundRes, "emptyOperations distinct from customerNotFound");

    // Từ chối thông báo rỗng / toàn khoảng trắng ở cả hai nhánh.
    checkThrows<std::invalid_argument>(
        [] { (void)CustomerOperationQueryResult::emptyOperations(sampleCustomer(), ""); },
        "emptyOperations rejects empty message");
    checkThrows<std::invalid_argument>(
        [] { (void)CustomerOperationQueryResult::emptyOperations(sampleCustomer(), "  \t\n "); },
        "emptyOperations rejects blank message");
    checkThrows<std::invalid_argument>(
        [] { (void)CustomerOperationQueryResult::customerNotFound(""); },
        "customerNotFound rejects empty reason");
    checkThrows<std::invalid_argument>(
        [] { (void)CustomerOperationQueryResult::customerNotFound("   "); },
        "customerNotFound rejects blank reason");
}

void testErrorBranches() {
    CustomerOperationQueryResult invalidFilter =
        CustomerOperationQueryResult::invalidFilterStatus("  Unknown filter status  ");
    check(invalidFilter.getStatus() == CustomerOperationQueryStatus::InvalidFilterStatus,
          "status is InvalidFilterStatus");
    check(!invalidFilter.getCustomerProfile().has_value(), "invalidFilterStatus has no profile");
    check(invalidFilter.getOperations().empty(), "invalidFilterStatus has empty operations");
    check(invalidFilter.getMessage().has_value() &&
              *invalidFilter.getMessage() == "Unknown filter status",
          "invalidFilterStatus reason trimmed");

    CustomerOperationQueryResult inconsistent =
        CustomerOperationQueryResult::dataInconsistency("\tMissing DebitNote DN-100\n");
    check(inconsistent.getStatus() == CustomerOperationQueryStatus::DataInconsistency,
          "status is DataInconsistency");
    check(!inconsistent.getCustomerProfile().has_value(), "dataInconsistency has no profile");
    check(inconsistent.getOperations().empty(), "dataInconsistency has empty operations");
    check(inconsistent.getMessage().has_value() &&
              *inconsistent.getMessage() == "Missing DebitNote DN-100",
          "dataInconsistency reason trimmed");

    CustomerOperationQueryResult unauthorized =
        CustomerOperationQueryResult::unauthorized(" Role not permitted ");
    check(unauthorized.getStatus() == CustomerOperationQueryStatus::Unauthorized,
          "status is Unauthorized");
    check(!unauthorized.getCustomerProfile().has_value(), "unauthorized has no profile");
    check(unauthorized.getOperations().empty(), "unauthorized has empty operations");
    check(unauthorized.getMessage().has_value() &&
              *unauthorized.getMessage() == "Role not permitted",
          "unauthorized reason trimmed");

    // Từ chối lý do rỗng / toàn khoảng trắng ở cả 3 nhánh lỗi còn lại.
    checkThrows<std::invalid_argument>(
        [] { (void)CustomerOperationQueryResult::invalidFilterStatus(""); },
        "invalidFilterStatus rejects empty reason");
    checkThrows<std::invalid_argument>(
        [] { (void)CustomerOperationQueryResult::invalidFilterStatus(" \t "); },
        "invalidFilterStatus rejects blank reason");
    checkThrows<std::invalid_argument>(
        [] { (void)CustomerOperationQueryResult::dataInconsistency(""); },
        "dataInconsistency rejects empty reason");
    checkThrows<std::invalid_argument>(
        [] { (void)CustomerOperationQueryResult::dataInconsistency(" \r\n "); },
        "dataInconsistency rejects blank reason");
    checkThrows<std::invalid_argument>(
        [] { (void)CustomerOperationQueryResult::unauthorized(""); },
        "unauthorized rejects empty reason");
    checkThrows<std::invalid_argument>(
        [] { (void)CustomerOperationQueryResult::unauthorized("   "); },
        "unauthorized rejects blank reason");
}

void testValueEqualityAndCopyMove() {
    Customer c1("CUST-001", "Nguyen Van A", "0912345678");
    Customer c1Updated("CUST-001", "Nguyen Van B", "0912345678");
    Customer c1DiffPhone("CUST-001", "Nguyen Van A", "0987654321");

    CustomerOperationQueryResult r1 =
        CustomerOperationQueryResult::found(c1, {sampleView("BK-001")});
    CustomerOperationQueryResult r2 =
        CustomerOperationQueryResult::found(c1, {sampleView("BK-001")});
    CustomerOperationQueryResult rDiffName =
        CustomerOperationQueryResult::found(c1Updated, {sampleView("BK-001")});
    CustomerOperationQueryResult rDiffPhone =
        CustomerOperationQueryResult::found(c1DiffPhone, {sampleView("BK-001")});
    CustomerOperationQueryResult rDiffOps =
        CustomerOperationQueryResult::found(c1, {sampleView("BK-002")});

    check(r1 == r2, "identical found results are equal");
    check(!(r1 != r2), "operator!= consistent for equal results");
    check(r1 != rDiffName, "same customerId with different fullName not equal");
    check(r1 != rDiffPhone, "same customerId with different phoneNumber not equal");
    check(r1 != rDiffOps, "different operations not equal");

    CustomerOperationQueryResult err1 = CustomerOperationQueryResult::unauthorized("Denied");
    CustomerOperationQueryResult err2 = CustomerOperationQueryResult::unauthorized("  Denied  ");
    CustomerOperationQueryResult err3 = CustomerOperationQueryResult::customerNotFound("Denied");
    check(err1 == err2, "equal error results match after trim");
    check(err1 != err3, "different error status with same reason not equal");

    // Kiểm tra operator==/!= cho nhánh emptyOperations (so đủ snapshot Customer và message).
    CustomerOperationQueryResult empty1 =
        CustomerOperationQueryResult::emptyOperations(c1, "No operations");
    CustomerOperationQueryResult empty2 =
        CustomerOperationQueryResult::emptyOperations(c1, "  No operations  ");
    CustomerOperationQueryResult emptyDiffName =
        CustomerOperationQueryResult::emptyOperations(c1Updated, "No operations");
    CustomerOperationQueryResult emptyDiffPhone =
        CustomerOperationQueryResult::emptyOperations(c1DiffPhone, "No operations");
    CustomerOperationQueryResult emptyDiffMsg =
        CustomerOperationQueryResult::emptyOperations(c1, "No matching operations");
    check(empty1 == empty2, "equal emptyOperations results match after trim");
    check(!(empty1 != empty2), "operator!= consistent for equal emptyOperations");
    check(empty1 != emptyDiffName, "emptyOperations with different fullName not equal");
    check(empty1 != emptyDiffPhone, "emptyOperations with different phoneNumber not equal");
    check(empty1 != emptyDiffMsg, "emptyOperations with different message not equal");

    CustomerOperationQueryResult copied = r1;
    check(copied == r1, "copy equals original");
    CustomerOperationQueryResult moved = std::move(copied);
    check(moved == r1, "move equals original");
}

} // namespace

int main() {
    testQueryStatusEnum();
    testFoundBranch();
    testEmptyOperationsVsCustomerNotFound();
    testErrorBranches();
    testValueEqualityAndCopyMove();

    if (g_failedChecks != 0) {
        std::cerr << "CustomerOperationQueryResultTest failed with " << g_failedChecks
                  << " error(s).\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
