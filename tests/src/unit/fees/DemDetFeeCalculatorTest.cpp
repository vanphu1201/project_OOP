#include "domain/fees/DemDetFeeCalculator.h"
#include <stdexcept>

namespace logistics {
void testDemDetFeeCalculator() {
    const DemDetFeeCalculator dem(FeeType::DEM);
    const DemDetFeeCalculator det(FeeType::DET);
    if (dem.getFeeType() != FeeType::DEM || det.getFeeType() != FeeType::DET)
        throw std::runtime_error("DemDetFeeCalculator wrong fee type");
    bool rejected = false;
    try {
        (void)DemDetFeeCalculator(FeeType::Freight);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    if (!rejected) throw std::runtime_error("DemDetFeeCalculator accepted freight");
}
}
