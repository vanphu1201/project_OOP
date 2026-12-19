#include "domain/customer/CustomerOperationQueryResult.h"

#include "domain/common/StringUtils.h"

#include <stdexcept>
#include <utility>

namespace logistics {

namespace {

bool sameCustomerSnapshot(const std::optional<Customer>& lhs,
                          const std::optional<Customer>& rhs) noexcept {
    if (lhs.has_value() != rhs.has_value()) {
        return false;
    }
    if (!lhs.has_value()) {
        return true;
    }
    return lhs->getCustomerId() == rhs->getCustomerId() &&
           lhs->getFullName() == rhs->getFullName() &&
           lhs->getPhoneNumber() == rhs->getPhoneNumber();
}

} // namespace

CustomerOperationQueryResult::CustomerOperationQueryResult(
    CustomerOperationQueryStatus status,
    std::optional<Customer> customerProfile,
    std::vector<CustomerOperationView> operations,
    std::optional<std::string> message)
    : status_(status),
      customerProfile_(std::move(customerProfile)),
      operations_(std::move(operations)),
      message_(std::move(message)) {}

CustomerOperationQueryResult CustomerOperationQueryResult::found(
    Customer customerProfile,
    std::vector<CustomerOperationView> operations) {
    if (operations.empty()) {
        throw std::invalid_argument(
            "CustomerOperationQueryResult::found requires non-empty operations.");
    }
    return CustomerOperationQueryResult(CustomerOperationQueryStatus::Found,
                                        std::move(customerProfile),
                                        std::move(operations),
                                        std::nullopt);
}

CustomerOperationQueryResult CustomerOperationQueryResult::emptyOperations(
    Customer customerProfile,
    std::string message) {
    std::string validatedMessage = text::requireNonBlank(message, "message");
    return CustomerOperationQueryResult(CustomerOperationQueryStatus::EmptyOperations,
                                        std::move(customerProfile),
                                        {},
                                        std::move(validatedMessage));
}

CustomerOperationQueryResult CustomerOperationQueryResult::customerNotFound(std::string reason) {
    std::string validatedReason = text::requireNonBlank(reason, "reason");
    return CustomerOperationQueryResult(CustomerOperationQueryStatus::CustomerNotFound,
                                        std::nullopt,
                                        {},
                                        std::move(validatedReason));
}

CustomerOperationQueryResult CustomerOperationQueryResult::invalidFilterStatus(std::string reason) {
    std::string validatedReason = text::requireNonBlank(reason, "reason");
    return CustomerOperationQueryResult(CustomerOperationQueryStatus::InvalidFilterStatus,
                                        std::nullopt,
                                        {},
                                        std::move(validatedReason));
}

CustomerOperationQueryResult CustomerOperationQueryResult::dataInconsistency(std::string reason) {
    std::string validatedReason = text::requireNonBlank(reason, "reason");
    return CustomerOperationQueryResult(CustomerOperationQueryStatus::DataInconsistency,
                                        std::nullopt,
                                        {},
                                        std::move(validatedReason));
}

CustomerOperationQueryResult CustomerOperationQueryResult::unauthorized(std::string reason) {
    std::string validatedReason = text::requireNonBlank(reason, "reason");
    return CustomerOperationQueryResult(CustomerOperationQueryStatus::Unauthorized,
                                        std::nullopt,
                                        {},
                                        std::move(validatedReason));
}

CustomerOperationQueryStatus CustomerOperationQueryResult::getStatus() const noexcept {
    return status_;
}

const std::optional<Customer>& CustomerOperationQueryResult::getCustomerProfile() const noexcept {
    return customerProfile_;
}

const std::vector<CustomerOperationView>&
CustomerOperationQueryResult::getOperations() const noexcept {
    return operations_;
}

const std::optional<std::string>& CustomerOperationQueryResult::getMessage() const noexcept {
    return message_;
}

bool CustomerOperationQueryResult::operator==(
    const CustomerOperationQueryResult& other) const noexcept {
    return status_ == other.status_ &&
           sameCustomerSnapshot(customerProfile_, other.customerProfile_) &&
           operations_ == other.operations_ &&
           message_ == other.message_;
}

bool CustomerOperationQueryResult::operator!=(
    const CustomerOperationQueryResult& other) const noexcept {
    return !(*this == other);
}

} // namespace logistics
