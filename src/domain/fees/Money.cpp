#include "domain/fees/Money.h"
#include <limits>
#include <stdexcept>

namespace logistics {
Money::Money(std::int64_t value) : value_(value) {
    if (value < 0) throw std::invalid_argument("Gia tri tien am");
}
std::int64_t Money::getValue() const noexcept { return value_; }
Money Money::operator+(Money other) const {
    if (other.value_ > std::numeric_limits<std::int64_t>::max() - value_)
        throw std::overflow_error("Tran so khi cong tien");
    return Money(value_ + other.value_);
}
Money Money::operator-(Money other) const {
    if (other.value_ > value_) throw std::invalid_argument("Ket qua tien am");
    return Money(value_ - other.value_);
}
Money Money::operator*(std::int64_t factor) const {
    if (factor < 0) throw std::invalid_argument("He so nhan am");
    if (factor != 0 && value_ > std::numeric_limits<std::int64_t>::max() / factor)
        throw std::overflow_error("Tran so khi nhan tien");
    return Money(value_ * factor);
}
bool Money::operator==(Money other) const noexcept { return value_ == other.value_; }
bool Money::operator!=(Money other) const noexcept { return !(*this == other); }
bool Money::operator<(Money other) const noexcept { return value_ < other.value_; }
bool Money::operator<=(Money other) const noexcept { return !(other < *this); }
bool Money::operator>(Money other) const noexcept { return other < *this; }
bool Money::operator>=(Money other) const noexcept { return !(*this < other); }
}
