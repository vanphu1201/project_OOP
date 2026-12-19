#include "domain/fees/DemDetFeeCalculator.h"
#include "domain/booking/Booking.h"
#include "domain/booking/Shipment.h"
#include "domain/transport/ShippingRoute.h"
#include <algorithm>
#include <stdexcept>
#include <type_traits>
#include <chrono>
#include <cstdint>

namespace logistics {
static_assert(std::is_same_v<DateTime::duration, std::chrono::seconds>,
              "Chot DateTime do Phu quan ly: can do chinh xac giay");
DemDetFeeCalculator::DemDetFeeCalculator(FeeType type) : type_(type) {
    if (type != FeeType::DEM && type != FeeType::DET)
        throw std::invalid_argument("Chi ho tro DEM/DET");
}
FeeType DemDetFeeCalculator::getFeeType() const noexcept { return type_; }
Money DemDetFeeCalculator::calculate(const FeeCalculationContext& context) const {
    const auto& shipment = context.shipment;
    const auto& lines = context.route.getShippingLineIds();
    if (context.booking.getBookingId() != shipment.getShipmentId() ||
        context.booking.getShippingLineId() != shipment.getShippingLineId() ||
        context.booking.getRouteId() != shipment.getRouteId() ||
        context.route.getShippingRouteId() != shipment.getRouteId() ||
        std::find(lines.begin(), lines.end(), shipment.getShippingLineId()) == lines.end() ||
        !context.tariff.appliesTo(shipment.getShippingLineId(), shipment.getRouteId(), context.tariffTime))
        throw std::invalid_argument("Du lieu DEM/DET khong khop");
    const auto arrived = shipment.getArrivedAt();
    const auto completed = shipment.getCompletedAt();
    if (!arrived || !completed || *completed < *arrived)
        throw std::invalid_argument("Thieu moc hoac sai thu tu moc DEM/DET");
    const auto freeDays = context.tariff.getFreeDays(type_);
    const auto& tiers = context.tariff.getTiers(type_);
    if (!freeDays || tiers.empty()) throw std::runtime_error("Thieu cau hinh DEM/DET");
    const auto elapsed = std::uint64_t(completed->time_since_epoch().count()) -
                         std::uint64_t(arrived->time_since_epoch().count());
    const auto freeSeconds = std::uint64_t(*freeDays) * 86400;
    if (elapsed <= freeSeconds) return Money(0);
    const auto excess = elapsed - freeSeconds;
    const auto overdueDays = excess / 86400 + (excess % 86400 != 0);
    Money total(0);
    for (const auto& tier : tiers) total = total + tier.calculateFee(overdueDays);
    return total;
}
}
