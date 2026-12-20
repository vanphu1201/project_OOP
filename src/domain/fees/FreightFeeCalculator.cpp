#include "domain/fees/FreightFeeCalculator.h"
#include "domain/booking/Booking.h"
#include "domain/booking/Shipment.h"
#include "domain/transport/ShippingRoute.h"
#include <stdexcept>

namespace logistics {
FeeType FreightFeeCalculator::getFeeType() const noexcept { return FeeType::Freight; }
Money FreightFeeCalculator::calculate(const FeeCalculationContext& context) const {
    const auto line = context.booking.getShippingLineId();
    const auto routeId = context.booking.getRouteId();
    if (context.tariffTime != context.booking.getBookingDate() ||
        context.booking.getBookingId() != context.shipment.getShipmentId() ||
        context.shipment.getShippingLineId() != line || context.shipment.getRouteId() != routeId ||
        context.route.getShippingRouteId() != routeId || context.route.getDistanceKm() <= 0 ||
        !context.route.isOperatedBy(line))
        throw std::invalid_argument("Du lieu cuoc khong khop");
    return context.tariff.lookupFreightRate(line, routeId, context.tariffTime)
           * context.route.getDistanceKm();
}
}
