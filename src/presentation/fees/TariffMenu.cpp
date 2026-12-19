#include "presentation/fees/TariffMenu.h"
#include <ostream>
#include <exception>
#include <initializer_list>

namespace logistics {
void TariffMenu::show(const Tariff& tariff, std::ostream& output) const {
    output << "Hang: " << tariff.getShippingLineId() << ", tuyen: " << tariff.getRouteId() << '\n';
    try {
        output << "Don gia cuoc/km: " << tariff.lookupFreightRate(
            tariff.getShippingLineId(), tariff.getRouteId(), tariff.getEffectiveFrom()).getValue() << '\n';
    } catch (const std::exception& ex) { output << ex.what() << '\n'; }
    for (auto type : {FeeType::DEM, FeeType::DET}) {
        output << (type == FeeType::DEM ? "DEM: " : "DET: ");
        auto days = tariff.getFreeDays(type);
        if (days) output << *days << " ngay mien phi\n";
        else output << "thieu cau hinh ngay mien phi\n";
        for (const auto& tier : tariff.getTiers(type)) {
            output << tier.getStartDay() << '-';
            if (tier.getEndDay()) output << *tier.getEndDay();
            else output << "vo han";
            output << ": " << tier.getDailyRate().getValue() << "/ngay\n";
        }
    }
}
}
