#include "domain/fees/Tariff.h"
#include <stdexcept>
#include <exception>
#include <optional>

namespace logistics {
void testTariff() {
    auto t = [](int seconds) { return DateTime::fromEpochSeconds(seconds); };
    Tariff tariff("L", "R", t(0), t(1000000), Money(10), 1, 0,
        {{1, 2, Money(100)}, {3, std::nullopt, Money(200)}},
        {{1, std::nullopt, Money(50)}}, {}, {{0, Money(500)}, {24, Money(100)}});
    if (tariff.lookupFreightRate("L","R",t(0)) != Money(10) ||
        tariff.appliesTo("L","R",t(1000000)) ||
        tariff.lookupCancellationFee("L","R",t(0),t(86400)) != Money(100) ||
        tariff.lookupCancellationFee("L","R",t(1),t(86400)) != Money(500) ||
        tariff.lookupCancellationFee("L","R",t(86400),t(86400)) != Money(500) ||
        tariff.lookupCancellationFee("L","R",t(86401),t(86400)) != Money(500))
        throw std::runtime_error("TariffTest boundary failed");
    const Tariff missing("L","R",t(0),t(100),std::nullopt,std::nullopt,0,{},{},{},{});
    if (missing.getFreeDays(FeeType::DEM) || missing.getFreeDays(FeeType::DET) != 0)
        throw std::runtime_error("Tariff missing configuration failed");
    auto rejects = [](auto action) {
        bool rejected = false;
        try { action(); } catch (const std::exception&) { rejected = true; }
        if (!rejected) throw std::runtime_error("Tariff accepted invalid config");
    };
    rejects([&]{ (void)missing.lookupFreightRate("L","R",t(0)); });
    rejects([&]{ (void)tariff.lookupFreightRate("X","R",t(0)); });
    rejects([&]{ (void)Tariff("L","R",t(0),t(100),Money(1),0,0,
        {{1,2,Money(5)},{4,std::nullopt,Money(10)}},{},{},{}); });
    rejects([&]{ (void)tariff.lookupSurcharge(static_cast<SurchargeType>(0),"L","R",t(0)); });
}
}
