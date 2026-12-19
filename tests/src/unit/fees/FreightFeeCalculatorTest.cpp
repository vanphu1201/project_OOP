#include "domain/fees/FreightFeeCalculator.h"
#include <stdexcept>
#include <type_traits>

namespace logistics {
void testFreightFeeCalculator() {
    static_assert(std::has_virtual_destructor_v<IFeeCalculator>);
    const FreightFeeCalculator calculator;
    const IFeeCalculator& policy = calculator;
    if (policy.getFeeType() != FeeType::Freight)
        throw std::runtime_error("FreightFeeCalculator wrong fee type");
}
}
