#include "domain/fees/FreightFeeCalculator.h"
#include "domain/booking/Booking.h"
#include "domain/booking/Shipment.h"
#include "domain/transport/ShippingRoute.h"
#include <stdexcept>
#include <type_traits>

namespace logistics {
void testFreightFeeCalculator() {
    static_assert(std::has_virtual_destructor_v<IFeeCalculator>);
    const FreightFeeCalculator calculator;
    const IFeeCalculator& policy = calculator;
    if (policy.getFeeType() != FeeType::Freight)
        throw std::runtime_error("FreightFeeCalculator wrong fee type");

    const DateTime bookingDate(2026, 12, 1, 9);
    const Booking booking("B1", "KH1", "L", "R", bookingDate,
                          bookingDate.addDays(2), {CargoItem("Rice", Money(100))});
    const Shipment shipment("B1", "L", "R", bookingDate);
    const ShippingRoute route("R", "Route", 120, {"L"});
    const Tariff tariff("L", "R", bookingDate, bookingDate.addDays(1),
                        Money(10), 0, 0, {}, {}, {}, {});
    if (policy.calculate({booking, shipment, route, tariff, bookingDate}) != Money(1200))
        throw std::runtime_error("FreightFeeCalculator incorrect freight");
    bool rejected = false;
    try { (void)policy.calculate({booking, shipment, route, tariff, bookingDate.addHours(1)}); }
    catch (const std::invalid_argument&) { rejected = true; }
    if (!rejected) throw std::runtime_error("FreightFeeCalculator ignored tariffTime");
}
}
