#include "domain/fees/Money.h"
#include <limits>
#include <stdexcept>
#include <cstdint>
#include <exception>

namespace logistics {
void testMoney() {
    auto require = [](bool ok) { if (!ok) throw std::runtime_error("MoneyTest failed"); };
    const auto maximum = std::numeric_limits<std::int64_t>::max();
    const Money a(10), b(3);
    require(a + b == Money(13) && a - b == Money(7) && a * 3 == Money(30));
    require(a == Money(10) && b < a && a >= b && a * 0 == Money(0));
    auto reject = [&](auto action) {
        bool failed = false; try { action(); } catch (const std::exception&) { failed = true; }
        require(failed);
    };
    reject([] { (void)Money(-1); });
    reject([&] { (void)(b - a); });
    reject([&] { (void)(Money(maximum) + Money(1)); });
    reject([&] { (void)(Money(maximum) * 2); });
    reject([&] { (void)(a * -1); });
}
}
