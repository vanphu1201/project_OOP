#include "domain/booking/CargoItem.h"

#include <cctype>
#include <stdexcept>
#include <string_view>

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

std::string validateProductName(std::string_view productName) {
    std::string trimmed = trimWhitespace(productName);
    if (trimmed.empty()) {
        throw std::invalid_argument("productName must not be empty or whitespace.");
    }
    return trimmed;
}

Money validatePositiveAmount(Money amount) {
    if (!(amount > Money(0))) {
        throw std::invalid_argument("CargoItem amount must be greater than zero.");
    }
    return amount;
}

} // namespace

CargoItem::CargoItem(std::string productName, Money amount)
    : productName_(validateProductName(productName)),
      amount_(validatePositiveAmount(amount)) {}

const std::string& CargoItem::getProductName() const noexcept {
    return productName_;
}

const Money& CargoItem::getAmount() const noexcept {
    return amount_;
}

bool CargoItem::operator==(const CargoItem& other) const noexcept {
    return productName_ == other.productName_ && amount_ == other.amount_;
}

bool CargoItem::operator!=(const CargoItem& other) const noexcept {
    return !(*this == other);
}

} // namespace logistics
