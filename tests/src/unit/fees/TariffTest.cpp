#include "domain/fees/Tariff.h"
#include <stdexcept>
#include <exception>
#include <optional>

namespace logistics {
void testTariff() {
    auto t = [](int seconds) { return DateTime::fromEpochSeconds(seconds); };
    Tariff tariff("L", "R", t(0), t(1000000), Money(10), 1, 0,
        {{1, 2, Money(100)}, {3, std::nullopt, Money(200)}},
        {{1, std::nullopt, Money(50)}}, {{SurchargeType::THC, Money(60)}}, {{0, Money(500)}, {24, Money(100)}});
    if (tariff.lookupFreightRate("L","R",t(0)) != Money(10) ||
        tariff.appliesTo("L","R",t(1000000)) ||
        tariff.lookupCancellationFee("L","R",t(0),t(86400)) != Money(100) ||
        tariff.lookupCancellationFee("L","R",t(1),t(86400)) != Money(500) ||
        tariff.lookupCancellationFee("L","R",t(86400),t(86400)) != Money(500) ||
        tariff.lookupCancellationFee("L","R",t(86401),t(86400)) != Money(500))
        throw std::runtime_error("TariffTest boundary failed");
    if (tariff.getFreightRate() != Money(10) ||
        tariff.getSurchargeRates().at(SurchargeType::THC) != Money(60) ||
        tariff.getCancellationRates().size() != 2 ||
        tariff.lookupSurcharge(SurchargeType::THC,"L","R",t(0)) != Money(60))
        throw std::runtime_error("Tariff getters failed");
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
    rejects([&]{ (void)tariff.lookupSurcharge(SurchargeType::SealFee,"L","R",t(0)); });
    auto rejectsEnum = [](auto action) {
        try { action(); } catch (const std::invalid_argument&) { return; }
        throw std::runtime_error("Tariff accepted invalid surcharge enum");
    };
    const auto invalid = static_cast<SurchargeType>(99);
    rejectsEnum([&]{ (void)tariff.lookupSurcharge(invalid, "L", "R", t(0)); });
    rejectsEnum([&]{ (void)Tariff("L","R",t(0),t(100),Money(1),0,0,
        {},{},{{invalid, Money(10)}},{}); });
    rejects([&]{ (void)Tariff("L X","R",t(0),t(100),Money(1),0,0, {},{},{},{}); });
    if (missing.getFreightRate() || !missing.getSurchargeRates().empty() ||
        !missing.getCancellationRates().empty()) throw std::runtime_error("Missing getters failed");
}
}
