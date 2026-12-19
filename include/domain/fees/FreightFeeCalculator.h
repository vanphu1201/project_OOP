#pragma once
#include "domain/fees/IFeeCalculator.h"

namespace logistics {
class FreightFeeCalculator final : public IFeeCalculator {
public:
    FeeType getFeeType() const noexcept override;
    Money calculate(const FeeCalculationContext& context) const override;
};
}
