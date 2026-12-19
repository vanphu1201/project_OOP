#include "domain/booking/Booking.h"

#include "domain/common/StringUtils.h"

#include <stdexcept>
#include <utility>

namespace logistics {

namespace {

DateTime validateCutOffTime(const DateTime& bookingDate, const DateTime& cutOffTime) {
    if (!(cutOffTime > bookingDate)) {
        throw std::invalid_argument("cutOffTime must be strictly after bookingDate.");
    }
    return cutOffTime;
}

std::vector<CargoItem> validateCargoItems(std::vector<CargoItem> cargoItems) {
    if (cargoItems.empty()) {
        throw std::invalid_argument("Booking must contain at least one CargoItem.");
    }
    return cargoItems;
}

} // namespace

Booking::Booking(std::string bookingId,
                 std::string customerId,
                 std::string shippingLineId,
                 std::string routeId,
                 DateTime bookingDate,
                 DateTime cutOffTime,
                 std::vector<CargoItem> cargoItems)
    : bookingId_(text::requireIdentifier(bookingId, "bookingId")),
      customerId_(text::requireIdentifier(customerId, "customerId")),
      shippingLineId_(text::requireIdentifier(shippingLineId, "shippingLineId")),
      routeId_(text::requireIdentifier(routeId, "routeId")),
      bookingDate_(bookingDate),
      cutOffTime_(validateCutOffTime(bookingDate, cutOffTime)),
      cargoItems_(validateCargoItems(std::move(cargoItems))),
      status_(BookingStatus::Issued) {}

const std::string& Booking::getBookingId() const noexcept {
    return bookingId_;
}

const std::string& Booking::getCustomerId() const noexcept {
    return customerId_;
}

const std::string& Booking::getShippingLineId() const noexcept {
    return shippingLineId_;
}

const std::string& Booking::getRouteId() const noexcept {
    return routeId_;
}

const DateTime& Booking::getBookingDate() const noexcept {
    return bookingDate_;
}

const DateTime& Booking::getCutOffTime() const noexcept {
    return cutOffTime_;
}

const std::vector<CargoItem>& Booking::getCargoItems() const noexcept {
    return cargoItems_;
}

BookingStatus Booking::getStatus() const noexcept {
    return status_;
}

void Booking::cancel() {
    if (status_ == BookingStatus::Cancelled) {
        throw std::logic_error("Booking is already Cancelled.");
    }
    status_ = BookingStatus::Cancelled;
}

Money Booking::calculateTotalCargoValue() const {
    Money total(0);
    for (const CargoItem& item : cargoItems_) {
        total = total + item.getAmount();
    }
    return total;
}

bool Booking::operator==(const Booking& other) const noexcept {
    return bookingId_ == other.bookingId_;
}

bool Booking::operator!=(const Booking& other) const noexcept {
    return !(*this == other);
}

} // namespace logistics
