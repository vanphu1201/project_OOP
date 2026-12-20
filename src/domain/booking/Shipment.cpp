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

Shipment Shipment::rehydrate(std::string shipmentId,
                             std::string shippingLineId,
                             std::string routeId,
                             std::optional<std::string> containerId,
                             ShipmentStatus status,
                             DateTime createdAt,
                             std::optional<DateTime> departedAt,
                             std::optional<DateTime> arrivedAt,
                             std::optional<DateTime> completedAt,
                             std::optional<DateTime> cancelledAt,
                             std::vector<SurchargeRecord> surcharges,
                             std::optional<Money> cancellationFee) {
    if (!isValidShipmentStatus(status)) {
        throw std::invalid_argument("Shipment rehydrate received an invalid ShipmentStatus.");
    }

    std::optional<std::string> cleanContainerId;
    if (containerId.has_value()) {
        cleanContainerId = text::requireIdentifier(*containerId, "containerId");
    }

    // Kiểm tra ràng buộc containerId, mốc thời gian và phí hủy theo đúng trạng thái vận hành.
    switch (status) {
        case ShipmentStatus::BookingIssued:
            if (departedAt.has_value() || arrivedAt.has_value() ||
                completedAt.has_value() || cancelledAt.has_value()) {
                throw std::invalid_argument(
                    "BookingIssued Shipment must not have departedAt, arrivedAt, completedAt, or cancelledAt.");
            }
            if (cancellationFee.has_value()) {
                throw std::invalid_argument(
                    "BookingIssued Shipment must not have cancellationFee.");
            }
            break;

        case ShipmentStatus::InTransit:
            if (!cleanContainerId.has_value()) {
                throw std::invalid_argument(
                    "InTransit Shipment must have an assigned containerId.");
            }
            if (!departedAt.has_value()) {
                throw std::invalid_argument(
                    "InTransit Shipment must have departedAt.");
            }
            if (*departedAt < createdAt) {
                throw std::invalid_argument(
                    "departedAt must not be earlier than createdAt.");
            }
            if (arrivedAt.has_value() || completedAt.has_value() || cancelledAt.has_value()) {
                throw std::invalid_argument(
                    "InTransit Shipment must not have arrivedAt, completedAt, or cancelledAt.");
            }
            if (cancellationFee.has_value()) {
                throw std::invalid_argument(
                    "InTransit Shipment must not have cancellationFee.");
            }
            break;

        case ShipmentStatus::ArrivedAtPort:
            if (!cleanContainerId.has_value()) {
                throw std::invalid_argument(
                    "ArrivedAtPort Shipment must have an assigned containerId.");
            }
            if (!departedAt.has_value() || !arrivedAt.has_value()) {
                throw std::invalid_argument(
                    "ArrivedAtPort Shipment must have both departedAt and arrivedAt.");
            }
            if (*departedAt < createdAt || *arrivedAt < *departedAt) {
                throw std::invalid_argument(
                    "ArrivedAtPort Shipment milestones must satisfy createdAt <= departedAt <= arrivedAt.");
            }
            if (completedAt.has_value() || cancelledAt.has_value()) {
                throw std::invalid_argument(
                    "ArrivedAtPort Shipment must not have completedAt or cancelledAt.");
            }
            if (cancellationFee.has_value()) {
                throw std::invalid_argument(
                    "ArrivedAtPort Shipment must not have cancellationFee.");
            }
            break;

        case ShipmentStatus::Completed:
            // Ở Completed, containerId có thể còn (chưa thu hồi) hoặc rỗng (đã thu hồi theo C-19).
            if (!departedAt.has_value() || !arrivedAt.has_value() || !completedAt.has_value()) {
                throw std::invalid_argument(
                    "Completed Shipment must have departedAt, arrivedAt, and completedAt.");
            }
            if (*departedAt < createdAt || *arrivedAt < *departedAt || *completedAt < *arrivedAt) {
                throw std::invalid_argument(
                    "Completed Shipment milestones must satisfy createdAt <= departedAt <= arrivedAt <= completedAt.");
            }
            if (cancelledAt.has_value() || cancellationFee.has_value()) {
                throw std::invalid_argument(
                    "Completed Shipment must not have cancelledAt or cancellationFee.");
            }
            break;

        case ShipmentStatus::Cancelled:
            // Ở Cancelled, containerId có thể còn (chưa thu hồi) hoặc rỗng (chưa gắn theo EC-5 hoặc đã thu hồi theo C-19).
            if (!cancelledAt.has_value()) {
                throw std::invalid_argument(
                    "Cancelled Shipment must have cancelledAt.");
            }
            if (*cancelledAt < createdAt) {
                throw std::invalid_argument(
                    "cancelledAt must not be earlier than createdAt.");
            }
            if (!cancellationFee.has_value() || !(*cancellationFee > Money(0))) {
                throw std::invalid_argument(
                    "Cancelled Shipment must have cancellationFee greater than zero.");
            }
            if (departedAt.has_value() || arrivedAt.has_value() || completedAt.has_value()) {
                throw std::invalid_argument(
                    "Cancelled Shipment must not have departedAt, arrivedAt, or completedAt.");
            }
            break;
    }

    // Kiểm tra bất biến danh sách phụ phí: recordedAt >= createdAt,
    // nếu Cancelled thì recordedAt <= cancelledAt, và không trùng SurchargeType (C-24).
    for (std::size_t i = 0; i < surcharges.size(); ++i) {
        if (surcharges[i].getRecordedAt() < createdAt) {
            throw std::invalid_argument(
                "Surcharge recordedAt must not be earlier than Shipment createdAt.");
        }
        if (status == ShipmentStatus::Cancelled && cancelledAt.has_value() &&
            surcharges[i].getRecordedAt() > *cancelledAt) {
            throw std::invalid_argument(
                "Cancelled Shipment surcharge recordedAt must not be later than cancelledAt.");
        }
        for (std::size_t j = i + 1; j < surcharges.size(); ++j) {
            if (surcharges[i].getSurchargeType() == surcharges[j].getSurchargeType()) {
                throw std::invalid_argument(
                    "Duplicate SurchargeType in Shipment surcharges.");
            }
        }
    }

    Shipment shipment(std::move(shipmentId),
                      std::move(shippingLineId),
                      std::move(routeId),
                      createdAt);
    shipment.containerId_ = std::move(cleanContainerId);
    shipment.status_ = status;
    shipment.departedAt_ = departedAt;
    shipment.arrivedAt_ = arrivedAt;
    shipment.completedAt_ = completedAt;
    shipment.cancelledAt_ = cancelledAt;
    shipment.surcharges_ = std::move(surcharges);
    shipment.cancellationFee_ = cancellationFee;
    return shipment;
}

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
    if (status_ != ShipmentStatus::BookingIssued) {
        throw std::logic_error("Container can only be assigned when Shipment is BookingIssued.");
    }
    if (containerId_.has_value()) {
        throw std::logic_error("Shipment already has an assigned container.");
    }
    std::string validatedContainerId = text::requireIdentifier(containerId, "containerId");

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
