#include "domain/fees/DemDetFeeCalculator.h"
#include "domain/booking/Booking.h"
#include "domain/booking/Shipment.h"
#include "domain/transport/ShippingRoute.h"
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

    const DateTime booked(2026, 12, 1, 9);
    const DateTime arrived(2026, 12, 5, 10);
    const Booking booking("B1", "KH1", "L", "R", booked,
                          booked.addDays(2), {CargoItem("Rice", Money(100))});
    const ShippingRoute route("R", "Route", 120, {"L"});
    const Tariff tariff("L", "R", booked, booked.addDays(30), Money(10), 1, 0,
                        {{1, 2, Money(100)}, {3, std::nullopt, Money(200)}},
                        {{1, std::nullopt, Money(50)}}, {}, {});
    auto calculateAt = [&](const DateTime& completed, const IFeeCalculator& policy) {
        Shipment shipment("B1", "L", "R", booked);
        shipment.assignContainer("C1");
        shipment.advanceStatus(ShipmentStatus::InTransit, booked.addDays(3));
        shipment.advanceStatus(ShipmentStatus::ArrivedAtPort, arrived);
        shipment.advanceStatus(ShipmentStatus::Completed, completed);
        return policy.calculate({booking, shipment, route, tariff, arrived});
    };
    if (calculateAt(arrived.addDays(1), dem) != Money(0) ||
        calculateAt(arrived.addDays(1).addSeconds(1), dem) != Money(100) ||
        calculateAt(arrived.addDays(3).addSeconds(1), dem) != Money(400) ||
        calculateAt(arrived.addDays(3).addSeconds(1), det) != Money(200))
        throw std::runtime_error("DemDetFeeCalculator date boundary failed");
}
}
