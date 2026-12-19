#include "domain/fees/DemDetTier.h"
#include <stdexcept>
namespace logistics {
void testDemDetTier() {
    const DemDetTier tier(3, 5, Money(100));
    if (tier.calculateFee(2) != Money(0) || tier.calculateFee(3) != Money(100) ||
        tier.calculateFee(9) != Money(300)) throw std::runtime_error("DemDetTierTest failed");
    const DemDetTier last(6, std::nullopt, Money(200));
    if (last.calculateFee(7) != Money(400)) throw std::runtime_error("DemDetTierTest failed");
    bool rejected = false;
    try { (void)DemDetTier(0, 3, Money(1)); } catch (const std::invalid_argument&) { rejected = true; }
    if (!rejected) throw std::runtime_error("DemDetTier invalid accepted");
}
}
