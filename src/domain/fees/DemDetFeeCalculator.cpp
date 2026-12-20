#include "domain/fees/DemDetFeeCalculator.h"
#include "domain/booking/Booking.h"
#include "domain/booking/Shipment.h"
#include "domain/transport/ShippingRoute.h"
#include <stdexcept>
#include <cstdint>

namespace logistics {
DemDetFeeCalculator::DemDetFeeCalculator(FeeType type) : type_(type) {
    if (type != FeeType::DEM && type != FeeType::DET)
        throw std::invalid_argument("Chi ho tro DEM/DET");
}
FeeType DemDetFeeCalculator::getFeeType() const noexcept { return type_; }
Money DemDetFeeCalculator::calculate(const FeeCalculationContext& context) const {
    const auto& shipment = context.shipment;
    if (context.booking.getBookingId() != shipment.getShipmentId() ||
        context.booking.getShippingLineId() != shipment.getShippingLineId() ||
        context.booking.getRouteId() != shipment.getRouteId() ||
        context.route.getShippingRouteId() != shipment.getRouteId() ||
        !context.route.isOperatedBy(shipment.getShippingLineId()) ||
        !context.tariff.appliesTo(shipment.getShippingLineId(), shipment.getRouteId(), context.tariffTime))
        throw std::invalid_argument("Du lieu DEM/DET khong khop");
    const auto arrived = shipment.getArrivedAt();
    const auto completed = shipment.getCompletedAt();
    if (!arrived || !completed || *completed < *arrived)
        throw std::invalid_argument("Thieu moc hoac sai thu tu moc DEM/DET");
    const auto freeDays = context.tariff.getFreeDays(type_);
    const auto& tiers = context.tariff.getTiers(type_);
    if (!freeDays || tiers.empty()) throw std::runtime_error("Thieu cau hinh DEM/DET");
    const auto elapsed = arrived->secondsUntil(*completed);
    const auto freeSeconds = static_cast<std::int64_t>(*freeDays) * DateTime::kSecondsPerDay;
    if (elapsed <= freeSeconds) return Money(0);
    const auto excess = elapsed - freeSeconds;
    const auto overdueDays = excess / DateTime::kSecondsPerDay +
                             (excess % DateTime::kSecondsPerDay != 0);
    Money total(0);
    for (const auto& tier : tiers) total = total + tier.calculateFee(overdueDays);
    return total;
}
}
