#pragma once
#include "domain/fees/IFeeCalculator.h"

namespace logistics {
class DemDetFeeCalculator final : public IFeeCalculator {
public:
    explicit DemDetFeeCalculator(FeeType type);
    FeeType getFeeType() const noexcept override;
    Money calculate(const FeeCalculationContext& context) const override;
private:
    FeeType type_;
};
}
