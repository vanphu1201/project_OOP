#include "domain/booking/Shipment.h"

#include "domain/common/StringUtils.h"

#include <stdexcept>
#include <utility>

namespace logistics {

Shipment::Shipment(std::string shipmentId,
                   std::string shippingLineId,
                   std::string routeId,
                   DateTime createdAt)
    : shipmentId_(text::requireIdentifier(shipmentId, "shipmentId")),
      shippingLineId_(text::requireIdentifier(shippingLineId, "shippingLineId")),
      routeId_(text::requireIdentifier(routeId, "routeId")),
      containerId_(std::nullopt),
      status_(ShipmentStatus::BookingIssued),
      createdAt_(createdAt),
      departedAt_(std::nullopt),
      arrivedAt_(std::nullopt),
      completedAt_(std::nullopt),
      cancelledAt_(std::nullopt),
      surcharges_(),
      cancellationFee_(std::nullopt) {}

const std::string& Shipment::getShipmentId() const noexcept {
    return shipmentId_;
}

const std::string& Shipment::getShippingLineId() const noexcept {
    return shippingLineId_;
}

const std::string& Shipment::getRouteId() const noexcept {
    return routeId_;
}

const std::optional<std::string>& Shipment::getContainerId() const noexcept {
    return containerId_;
}

ShipmentStatus Shipment::getStatus() const noexcept {
    return status_;
}

const DateTime& Shipment::getCreatedAt() const noexcept {
    return createdAt_;
}

const std::optional<DateTime>& Shipment::getDepartedAt() const noexcept {
    return departedAt_;
}

const std::optional<DateTime>& Shipment::getArrivedAt() const noexcept {
    return arrivedAt_;
}

const std::optional<DateTime>& Shipment::getCompletedAt() const noexcept {
    return completedAt_;
}

const std::optional<DateTime>& Shipment::getCancelledAt() const noexcept {
    return cancelledAt_;
}

const std::vector<SurchargeRecord>& Shipment::getSurcharges() const noexcept {
    return surcharges_;
}

const std::optional<Money>& Shipment::getCancellationFee() const noexcept {
    return cancellationFee_;
}

void Shipment::advanceStatus(ShipmentStatus next, const DateTime& time) {
    if (!isValidShipmentStatus(next)) {
        throw std::invalid_argument("Shipment advanceStatus received an invalid target status.");
    }
    if (next == ShipmentStatus::Cancelled) {
        throw std::logic_error("Shipment cannot transition to Cancelled via advanceStatus; use cancel().");
    }
    if (isTerminalShipmentStatus(status_)) {
        throw std::logic_error("Shipment is in a terminal status and cannot advance further.");
    }

    if (status_ == ShipmentStatus::BookingIssued && next == ShipmentStatus::InTransit) {
        if (!containerId_.has_value()) {
            throw std::logic_error("Shipment must have an assigned container before transitioning to InTransit.");
        }
        if (time < createdAt_) {
            throw std::invalid_argument("departedAt must not be earlier than createdAt.");
        }
        departedAt_ = time;
        status_ = next;
        return;
    }

    if (status_ == ShipmentStatus::InTransit && next == ShipmentStatus::ArrivedAtPort) {
        if (!departedAt_.has_value()) {
            throw std::logic_error("Shipment missing departedAt milestone.");
        }
        if (time < *departedAt_) {
            throw std::invalid_argument("arrivedAt must not be earlier than departedAt.");
        }
        arrivedAt_ = time;
        status_ = next;
        return;
    }

    if (status_ == ShipmentStatus::ArrivedAtPort && next == ShipmentStatus::Completed) {
        if (!arrivedAt_.has_value()) {
            throw std::logic_error("Shipment missing arrivedAt milestone.");
        }
        if (time < *arrivedAt_) {
            throw std::invalid_argument("completedAt must not be earlier than arrivedAt.");
        }
        completedAt_ = time;
        status_ = next;
        return;
    }

    throw std::logic_error("Invalid sequential Shipment status transition.");
}

void Shipment::cancel(const Money& fee, const DateTime& time) {
    if (status_ != ShipmentStatus::BookingIssued) {
        throw std::logic_error("Shipment can only be cancelled from BookingIssued status.");
    }
    if (!(fee > Money(0))) {
        throw std::invalid_argument("Shipment cancellationFee must be greater than zero.");
    }
    if (time < createdAt_) {
        throw std::invalid_argument("cancelledAt must not be earlier than createdAt.");
    }

    cancellationFee_ = fee;
    cancelledAt_ = time;
    status_ = ShipmentStatus::Cancelled;
}

void Shipment::assignContainer(std::string containerId) {
    std::string validatedContainerId = text::requireIdentifier(containerId, "containerId");
    if (status_ != ShipmentStatus::BookingIssued) {
        throw std::logic_error("Container can only be assigned when Shipment is BookingIssued.");
    }
    if (containerId_.has_value()) {
        throw std::logic_error("Shipment already has an assigned container.");
    }

    containerId_ = std::move(validatedContainerId);
}

void Shipment::detachContainer() {
    if (!containerId_.has_value()) {
        throw std::logic_error("Shipment has no assigned container to detach.");
    }
    if (status_ != ShipmentStatus::BookingIssued &&
        status_ != ShipmentStatus::Completed &&
        status_ != ShipmentStatus::Cancelled) {
        throw std::logic_error(
            "Container can only be detached when Shipment is BookingIssued, Completed, or Cancelled.");
    }

    containerId_.reset();
}

void Shipment::addSurcharge(const SurchargeRecord& record) {
    if (status_ == ShipmentStatus::Cancelled) {
        throw std::logic_error("Cannot add surcharge to a Cancelled Shipment.");
    }
    if (record.getRecordedAt() < createdAt_) {
        throw std::invalid_argument("Surcharge recordedAt must not be earlier than Shipment createdAt.");
    }
    for (const SurchargeRecord& existing : surcharges_) {
        if (existing.getSurchargeType() == record.getSurchargeType()) {
            throw std::logic_error("Duplicate SurchargeType on the same Shipment.");
        }
    }

    surcharges_.push_back(record);
}

void Shipment::removeSurcharge(SurchargeType type) {
    if (!isValidSurchargeType(type)) {
        throw std::invalid_argument("removeSurcharge received an invalid SurchargeType.");
    }
    if (status_ == ShipmentStatus::Cancelled) {
        throw std::logic_error("Cannot remove surcharge from a Cancelled Shipment.");
    }

    for (auto it = surcharges_.begin(); it != surcharges_.end(); ++it) {
        if (it->getSurchargeType() == type) {
            surcharges_.erase(it);
            return;
        }
    }

    throw std::logic_error("SurchargeType not found on Shipment.");
}

bool Shipment::operator==(const Shipment& other) const noexcept {
    return shipmentId_ == other.shipmentId_;
}

bool Shipment::operator!=(const Shipment& other) const noexcept {
    return !(*this == other);
}

} // namespace logistics
