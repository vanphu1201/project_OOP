#include "domain/booking/Booking.h"

#include <cctype>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace logistics {

namespace {

std::string trimWhitespace(std::string_view input) {
    std::size_t first = 0;
    while (first < input.size() &&
           std::isspace(static_cast<unsigned char>(input[first])) != 0) {
        ++first;
    }

    std::size_t last = input.size();
    while (last > first &&
           std::isspace(static_cast<unsigned char>(input[last - 1])) != 0) {
        --last;
    }

    return std::string(input.substr(first, last - first));
}

std::string validateNonBlankId(std::string_view value, const char* fieldName) {
    std::string trimmed = trimWhitespace(value);
    if (trimmed.empty()) {
        throw std::invalid_argument(std::string(fieldName) + " must not be empty or whitespace.");
    }
    return trimmed;
}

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
    : bookingId_(validateNonBlankId(bookingId, "bookingId")),
      customerId_(validateNonBlankId(customerId, "customerId")),
      shippingLineId_(validateNonBlankId(shippingLineId, "shippingLineId")),
      routeId_(validateNonBlankId(routeId, "routeId")),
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
        total += item.getAmount();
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
