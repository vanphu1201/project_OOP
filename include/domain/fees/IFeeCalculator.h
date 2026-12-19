#pragma once
#include "domain/fees/Tariff.h"

namespace logistics {
class Booking;
class Shipment;
class ShippingRoute;

struct FeeCalculationContext {
    const Booking& booking;
    const Shipment& shipment;
    const ShippingRoute& route;
    const Tariff& tariff;
    DateTime tariffTime;
};

// Kết quả Money hoặc ngoại lệ; không lưu hay sửa chứng từ.
class IFeeCalculator {
public:
    virtual ~IFeeCalculator() = default;
    virtual FeeType getFeeType() const noexcept = 0;
    virtual Money calculate(const FeeCalculationContext& context) const = 0;
};
}
