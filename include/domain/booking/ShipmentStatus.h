#pragma once

#include <string_view>

namespace logistics {

// Tập 5 trạng thái vận hành của Shipment (C-13, EC-2):
// - BookingIssued -> InTransit -> ArrivedAtPort -> Completed
// - BookingIssued -> Cancelled
// Tách biệt hoàn toàn với CustomerOperationStatus.
enum class ShipmentStatus {
    BookingIssued,
    InTransit,
    ArrivedAtPort,
    Completed,
    Cancelled
};

constexpr bool isValidShipmentStatus(ShipmentStatus status) noexcept {
    switch (status) {
        case ShipmentStatus::BookingIssued:
        case ShipmentStatus::InTransit:
        case ShipmentStatus::ArrivedAtPort:
        case ShipmentStatus::Completed:
        case ShipmentStatus::Cancelled:
            return true;
    }
    return false;
}

constexpr bool isTerminalShipmentStatus(ShipmentStatus status) noexcept {
    return status == ShipmentStatus::Completed || status == ShipmentStatus::Cancelled;
}

constexpr std::string_view toString(ShipmentStatus status) noexcept {
    switch (status) {
        case ShipmentStatus::BookingIssued:
            return "BookingIssued";
        case ShipmentStatus::InTransit:
            return "InTransit";
        case ShipmentStatus::ArrivedAtPort:
            return "ArrivedAtPort";
        case ShipmentStatus::Completed:
            return "Completed";
        case ShipmentStatus::Cancelled:
            return "Cancelled";
    }
    return "";
}

} // namespace logistics
