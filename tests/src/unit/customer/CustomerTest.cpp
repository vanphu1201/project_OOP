#include "domain/customer/Customer.h"

#include <cstdlib>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>

namespace {

using logistics::Customer;

static_assert(std::is_copy_constructible_v<Customer>, "Customer must be copy-constructible");
static_assert(std::is_copy_assignable_v<Customer>, "Customer must be copy-assignable");
static_assert(std::is_move_constructible_v<Customer>, "Customer must be move-constructible");
static_assert(std::is_move_assignable_v<Customer>, "Customer must be move-assignable");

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

void testValidConstructionAndTrimming() {
    Customer c("CUST-001", "Nguyen Van A", "0912345678");
    check(c.getCustomerId() == "CUST-001", "customerId matches");
    check(c.getFullName() == "Nguyen Van A", "fullName matches");
    check(c.getPhoneNumber() == "0912345678", "phoneNumber matches");

    Customer trimmed("  CUST-002 \t", "  Tran Thi B \n", "0000000000");
    check(trimmed.getCustomerId() == "CUST-002", "customerId trimmed");
    check(trimmed.getFullName() == "Tran Thi B", "fullName trimmed");
    check(trimmed.getPhoneNumber() == "0000000000", "all-zero 10-digit phone valid");

    // Kiểm tra StringUtils::isAsciiWhitespace an toàn với chuỗi UTF-8 tiếng Việt và mọi khoảng trắng ASCII.
    Customer utf8Customer("\f\vCUST-003\r\n", " \t\f\vNguyễn Văn Á\r\n ", "0901234567");
    check(utf8Customer.getCustomerId() == "CUST-003", "customerId trims ASCII form-feed/vertical-tab");
    check(utf8Customer.getFullName() == "Nguyễn Văn Á",
          "UTF-8 Vietnamese fullName preserved after ASCII trim");
}

void testInvalidConstruction() {
    // C1-1, C1-2: customerId rỗng hoặc toàn khoảng trắng.
    checkThrows<std::invalid_argument>(
        [] { Customer("", "Nguyen Van A", "0912345678"); },
        "empty customerId rejected");
    checkThrows<std::invalid_argument>(
        [] { Customer("   \t\n ", "Nguyen Van A", "0912345678"); },
        "whitespace customerId rejected");
    checkThrows<std::invalid_argument>(
        [] { Customer("CUST 001", "Nguyen Van A", "0912345678"); },
        "internal space in customerId rejected");

    // C1-3: fullName rỗng hoặc toàn khoảng trắng.
    checkThrows<std::invalid_argument>(
        [] { Customer("CUST-001", "", "0912345678"); },
        "empty fullName rejected");
    checkThrows<std::invalid_argument>(
        [] { Customer("CUST-001", "   \r\n", "0912345678"); },
        "whitespace fullName rejected");

    // C1-4: phoneNumber phải đúng 10 chữ số 0-9.
    checkThrows<std::invalid_argument>(
        [] { Customer("CUST-001", "Nguyen Van A", ""); },
        "empty phone rejected");
    checkThrows<std::invalid_argument>(
        [] { Customer("CUST-001", "Nguyen Van A", "091234567"); },
        "9-digit phone rejected");
    checkThrows<std::invalid_argument>(
        [] { Customer("CUST-001", "Nguyen Van A", "09123456789"); },
        "11-digit phone rejected");
    checkThrows<std::invalid_argument>(
        [] { Customer("CUST-001", "Nguyen Van A", "091234567a"); },
        "alpha char in phone rejected");
    checkThrows<std::invalid_argument>(
        [] { Customer("CUST-001", "Nguyen Van A", "+849123456"); },
        "symbol in phone rejected");
    checkThrows<std::invalid_argument>(
        [] { Customer("CUST-001", "Nguyen Van A", " 091234567"); },
        "leading space in phone rejected");
    checkThrows<std::invalid_argument>(
        [] { Customer("CUST-001", "Nguyen Van A", "0912 34567"); },
        "internal space in phone rejected");
}

void testUpdateProfileValid() {
    Customer c("CUST-010", "Nguyen Van A", "0912345678");

    c.updateProfile(std::optional<std::string>("  Le Van C  "), std::nullopt);
    check(c.getCustomerId() == "CUST-010", "customerId immutable after name update");
    check(c.getFullName() == "Le Van C", "fullName updated and trimmed");
    check(c.getPhoneNumber() == "0912345678", "phoneNumber preserved");

    c.updateProfile(std::nullopt, std::optional<std::string>("0987654321"));
    check(c.getCustomerId() == "CUST-010", "customerId immutable after phone update");
    check(c.getFullName() == "Le Van C", "fullName preserved");
    check(c.getPhoneNumber() == "0987654321", "phoneNumber updated");

    c.updateProfile(std::optional<std::string>("Pham Thi D"),
                    std::optional<std::string>("0123456789"));
    check(c.getCustomerId() == "CUST-010", "customerId immutable after dual update");
    check(c.getFullName() == "Pham Thi D", "fullName updated in dual update");
    check(c.getPhoneNumber() == "0123456789", "phoneNumber updated in dual update");
}

void testUpdateProfileAtomicRejection() {
    Customer c("CUST-020", "Original Name", "0912345678");

    // Cả hai trường đều rỗng (EC1-2 / EC1-19).
    checkThrows<std::invalid_argument>(
        [&] { c.updateProfile(std::nullopt, std::nullopt); },
        "updateProfile with both nullopt rejected");
    check(c.getFullName() == "Original Name" && c.getPhoneNumber() == "0912345678",
          "state unchanged after empty updateProfile");

    // Tên hợp lệ nhưng số điện thoại sai -> từ chối cả thao tác (EC1-3).
    checkThrows<std::invalid_argument>(
        [&] {
            c.updateProfile(std::optional<std::string>("Valid New Name"),
                            std::optional<std::string>("12345"));
        },
        "updateProfile with valid name and invalid phone rejected");
    check(c.getFullName() == "Original Name", "fullName unchanged on atomic failure");
    check(c.getPhoneNumber() == "0912345678", "phoneNumber unchanged on atomic failure");

    // Tên sai nhưng số điện thoại hợp lệ -> từ chối cả thao tác (EC1-2).
    checkThrows<std::invalid_argument>(
        [&] {
            c.updateProfile(std::optional<std::string>("   "),
                            std::optional<std::string>("0987654321"));
        },
        "updateProfile with blank name and valid phone rejected");
    check(c.getFullName() == "Original Name", "fullName unchanged when name blank");
    check(c.getPhoneNumber() == "0912345678", "phoneNumber unchanged when name blank");
}

void testEqualityByCustomerId() {
    Customer c1("CUST-100", "Name One", "0912345678");
    Customer c2("CUST-100", "Name Two", "0987654321");
    Customer c3("CUST-200", "Name One", "0912345678");

    check(c1 == c2, "customers with same customerId are equal");
    check(!(c1 != c2), "operator!= consistent for equal customers");
    check(c1 != c3, "customers with different customerId are not equal");
    check(!(c1 == c3), "operator== consistent for different customers");
}

} // namespace

int main() {
    testValidConstructionAndTrimming();
    testInvalidConstruction();
    testUpdateProfileValid();
    testUpdateProfileAtomicRejection();
    testEqualityByCustomerId();

    if (g_failedChecks != 0) {
        std::cerr << "CustomerTest failed with " << g_failedChecks << " error(s).\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
