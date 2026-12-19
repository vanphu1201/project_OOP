#include "domain/booking/CargoItem.h"

#include "domain/common/StringUtils.h"

#include <stdexcept>

namespace logistics {

namespace {

Money validatePositiveAmount(Money amount) {
    if (!(amount > Money(0))) {
        throw std::invalid_argument("CargoItem amount must be greater than zero.");
    }
    return amount;
}

} // namespace

CargoItem::CargoItem(std::string productName, Money amount)
    : productName_(text::requireNonBlank(productName, "productName")),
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
