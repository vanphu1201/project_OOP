#include "domain/booking/CargoItem.h"

#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <type_traits>

namespace {

using logistics::CargoItem;
using logistics::Money;

static_assert(std::is_copy_constructible_v<CargoItem>, "CargoItem must be copy-constructible");
static_assert(std::is_copy_assignable_v<CargoItem>, "CargoItem must be copy-assignable");
static_assert(std::is_move_constructible_v<CargoItem>, "CargoItem must be move-constructible");
static_assert(std::is_move_assignable_v<CargoItem>, "CargoItem must be move-assignable");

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
    CargoItem item("Electronic Components", Money(1500000));
    check(item.getProductName() == "Electronic Components", "productName matches");
    check(item.getAmount() == Money(1500000), "amount matches");

    // Trim khoảng trắng đầu/cuối (C-06), bảo toàn nguyên vẹn chuỗi UTF-8 tiếng Việt.
    CargoItem trimmed("  \t Rice Bag 50kg \r\n", Money(1));
    check(trimmed.getProductName() == "Rice Bag 50kg", "productName trimmed");
    check(trimmed.getAmount() == Money(1), "minimum positive amount accepted");

    CargoItem utf8Item(" \f\vGạo ST25 xuất khẩu\t\n ", Money(50000));
    check(utf8Item.getProductName() == "Gạo ST25 xuất khẩu",
          "UTF-8 Vietnamese productName preserved after ASCII trim");
}

void testInvalidConstruction() {
    // productName rỗng hoặc toàn khoảng trắng (C-06).
    checkThrows<std::invalid_argument>(
        [] { CargoItem("", Money(100)); },
        "empty productName rejected");
    checkThrows<std::invalid_argument>(
        [] { CargoItem("   \t\n\r ", Money(100)); },
        "whitespace-only productName rejected");

    // amount <= Money(0) (C-04, C-06): Money(0) kiểm tra biên > Money(0) của CargoItem;
    // Money(-1)/Money(-50000) được bảo vệ từ gốc bởi constructor Money.
    checkThrows<std::invalid_argument>(
        [] { CargoItem("Valid Cargo", Money(0)); },
        "zero amount rejected");
    checkThrows<std::invalid_argument>(
        [] { CargoItem("Valid Cargo", Money(-1)); },
        "negative amount -1 rejected");
    checkThrows<std::invalid_argument>(
        [] { CargoItem("Valid Cargo", Money(-50000)); },
        "negative amount rejected");
}

void testValueEqualityAndDuplicates() {
    CargoItem a("Coffee Beans", Money(250000));
    CargoItem b("  Coffee Beans  ", Money(250000));
    CargoItem c("Coffee Beans", Money(300000));
    CargoItem d("Pepper", Money(250000));

    // C-23: trùng tên hoặc trùng toàn bộ giá trị vẫn hợp lệ độc lập.
    check(a == b, "CargoItems with same trimmed name and amount are equal");
    check(!(a != b), "operator!= consistent for equal CargoItems");
    check(a != c, "CargoItems with different amount are not equal");
    check(a != d, "CargoItems with different productName are not equal");
    check(!(a == c), "operator== false for different amount");
    check(!(a == d), "operator== false for different productName");
}

} // namespace

int main() {
    testValidConstructionAndTrimming();
    testInvalidConstruction();
    testValueEqualityAndDuplicates();

    if (g_failedChecks != 0) {
        std::cerr << "CargoItemTest failed with " << g_failedChecks << " error(s).\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
