#include "domain/customer/CustomerOperationView.h"

#include "domain/common/StringUtils.h"

#include <stdexcept>
#include <utility>

namespace logistics {

namespace {

std::vector<CargoItem> validateCargoItems(std::vector<CargoItem> cargoItems) {
    if (cargoItems.empty()) {
        throw std::invalid_argument("CustomerOperationView must contain at least one CargoItem.");
    }
    return cargoItems;
}

ShipmentStatus validateShipmentStatus(ShipmentStatus status) {
    if (!isValidShipmentStatus(status)) {
        throw std::invalid_argument("CustomerOperationView received an invalid ShipmentStatus.");
    }
    return status;
}

CustomerOperationStatus validateOperationStatus(CustomerOperationStatus status) {
    if (!isValidCustomerOperationStatus(status)) {
        throw std::invalid_argument(
            "CustomerOperationView received an invalid CustomerOperationStatus.");
    }
    return status;
}

std::optional<std::string> validateOptionalDebitNoteId(
    const std::optional<std::string>& issuedDebitNoteId) {
    if (!issuedDebitNoteId.has_value()) {
        return std::nullopt;
    }
    return text::requireIdentifier(*issuedDebitNoteId, "issuedDebitNoteId");
}

void validateCrossFieldConsistency(CustomerOperationStatus operationStatus,
                                   ShipmentStatus shipmentStatus,
                                   const std::optional<std::string>& issuedDebitNoteId) {
    switch (operationStatus) {
        case CustomerOperationStatus::InProgress:
            if (issuedDebitNoteId.has_value() || shipmentStatus == ShipmentStatus::Cancelled) {
                throw std::invalid_argument(
                    "InProgress requires empty issuedDebitNoteId and non-Cancelled ShipmentStatus.");
            }
            return;
        case CustomerOperationStatus::CancelledPendingDebitNote:
            if (issuedDebitNoteId.has_value() || shipmentStatus != ShipmentStatus::Cancelled) {
                throw std::invalid_argument(
                    "CancelledPendingDebitNote requires empty issuedDebitNoteId and Cancelled ShipmentStatus.");
            }
            return;
        case CustomerOperationStatus::Completed:
            if (!issuedDebitNoteId.has_value() || shipmentStatus != ShipmentStatus::Completed) {
                throw std::invalid_argument(
                    "Completed requires non-empty issuedDebitNoteId and Completed ShipmentStatus.");
            }
            return;
        case CustomerOperationStatus::Cancelled:
            if (!issuedDebitNoteId.has_value() || shipmentStatus != ShipmentStatus::Cancelled) {
                throw std::invalid_argument(
                    "Cancelled requires non-empty issuedDebitNoteId and Cancelled ShipmentStatus.");
            }
            return;
    }
    throw std::invalid_argument("CustomerOperationView received an invalid CustomerOperationStatus.");
}

} // namespace

CustomerOperationView::CustomerOperationView(std::string bookingId,
                                             DateTime bookingDate,
                                             std::vector<CargoItem> cargoItems,
                                             ShipmentStatus shipmentStatus,
                                             CustomerOperationStatus operationStatus,
                                             std::optional<std::string> issuedDebitNoteId)
    : bookingId_(text::requireIdentifier(bookingId, "bookingId")),
      bookingDate_(bookingDate),
      cargoItems_(validateCargoItems(std::move(cargoItems))),
      shipmentStatus_(validateShipmentStatus(shipmentStatus)),
      operationStatus_(validateOperationStatus(operationStatus)),
      issuedDebitNoteId_(validateOptionalDebitNoteId(issuedDebitNoteId)) {
    validateCrossFieldConsistency(operationStatus_, shipmentStatus_, issuedDebitNoteId_);
}

const std::string& CustomerOperationView::getBookingId() const noexcept {
    return bookingId_;
}

const DateTime& CustomerOperationView::getBookingDate() const noexcept {
    return bookingDate_;
}

const std::vector<CargoItem>& CustomerOperationView::getCargoItems() const noexcept {
    return cargoItems_;
}

ShipmentStatus CustomerOperationView::getShipmentStatus() const noexcept {
    return shipmentStatus_;
}

CustomerOperationStatus CustomerOperationView::getOperationStatus() const noexcept {
    return operationStatus_;
}

const std::optional<std::string>& CustomerOperationView::getIssuedDebitNoteId() const noexcept {
    return issuedDebitNoteId_;
}

bool CustomerOperationView::operator==(const CustomerOperationView& other) const noexcept {
    return bookingId_ == other.bookingId_ &&
           bookingDate_ == other.bookingDate_ &&
           cargoItems_ == other.cargoItems_ &&
           shipmentStatus_ == other.shipmentStatus_ &&
           operationStatus_ == other.operationStatus_ &&
           issuedDebitNoteId_ == other.issuedDebitNoteId_;
}

bool CustomerOperationView::operator!=(const CustomerOperationView& other) const noexcept {
    return !(*this == other);
}

} // namespace logistics
