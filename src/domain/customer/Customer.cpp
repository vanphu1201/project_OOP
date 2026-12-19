#include "domain/customer/Customer.h"

#include "domain/common/StringUtils.h"

#include <stdexcept>
#include <string_view>
#include <utility>

namespace logistics {

namespace {

std::string validatePhoneNumber(std::string_view phoneNumber) {
    if (phoneNumber.size() != 10) {
        throw std::invalid_argument("phoneNumber must contain exactly 10 digits.");
    }
    for (char ch : phoneNumber) {
        if (ch < '0' || ch > '9') {
            throw std::invalid_argument("phoneNumber must contain only ASCII digits 0-9.");
        }
    }
    return std::string(phoneNumber);
}

} // namespace

Customer::Customer(std::string customerId, std::string fullName, std::string phoneNumber)
    : customerId_(text::requireIdentifier(customerId, "customerId")),
      fullName_(text::requireNonBlank(fullName, "fullName")),
      phoneNumber_(validatePhoneNumber(phoneNumber)) {}

const std::string& Customer::getCustomerId() const noexcept {
    return customerId_;
}

const std::string& Customer::getFullName() const noexcept {
    return fullName_;
}

const std::string& Customer::getPhoneNumber() const noexcept {
    return phoneNumber_;
}

void Customer::updateProfile(const std::optional<std::string>& newFullName,
                             const std::optional<std::string>& newPhoneNumber) {
    if (!newFullName.has_value() && !newPhoneNumber.has_value()) {
        throw std::invalid_argument("updateProfile requires at least one field to update.");
    }

    // Xác thực toàn bộ trước khi thay đổi trạng thái (đảm bảo bất biến khi có lỗi).
    std::optional<std::string> validatedFullName;
    if (newFullName.has_value()) {
        validatedFullName = text::requireNonBlank(*newFullName, "fullName");
    }

    std::optional<std::string> validatedPhoneNumber;
    if (newPhoneNumber.has_value()) {
        validatedPhoneNumber = validatePhoneNumber(*newPhoneNumber);
    }

    if (validatedFullName.has_value()) {
        fullName_ = std::move(*validatedFullName);
    }
    if (validatedPhoneNumber.has_value()) {
        phoneNumber_ = std::move(*validatedPhoneNumber);
    }
}

bool Customer::operator==(const Customer& other) const noexcept {
    return customerId_ == other.customerId_;
}

bool Customer::operator!=(const Customer& other) const noexcept {
    return !(*this == other);
}

} // namespace logistics
