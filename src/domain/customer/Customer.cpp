#include "domain/customer/Customer.h"

#include <cctype>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace logistics {

namespace {

// Loại bỏ khoảng trắng ASCII ở hai đầu chuỗi.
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

std::string validateNonBlank(std::string_view value, const char* fieldName) {
    std::string trimmed = trimWhitespace(value);
    if (trimmed.empty()) {
        throw std::invalid_argument(std::string(fieldName) + " must not be empty or whitespace.");
    }
    return trimmed;
}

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
    : customerId_(validateNonBlank(customerId, "customerId")),
      fullName_(validateNonBlank(fullName, "fullName")),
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
        validatedFullName = validateNonBlank(*newFullName, "fullName");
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
