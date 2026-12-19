#include "domain/customer/CustomerOperation.h"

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

} // namespace

CustomerOperation::CustomerOperation(std::string customerId, std::string bookingId)
    : customerId_(validateNonBlankId(customerId, "customerId")),
      bookingId_(validateNonBlankId(bookingId, "bookingId")),
      status_(CustomerOperationStatus::InProgress),
      issuedDebitNoteId_(std::nullopt) {}

const std::string& CustomerOperation::getCustomerId() const noexcept {
    return customerId_;
}

const std::string& CustomerOperation::getBookingId() const noexcept {
    return bookingId_;
}

CustomerOperationStatus CustomerOperation::getStatus() const noexcept {
    return status_;
}

const std::optional<std::string>& CustomerOperation::getIssuedDebitNoteId() const noexcept {
    return issuedDebitNoteId_;
}

bool CustomerOperation::isTerminal() const noexcept {
    return isTerminalCustomerOperationStatus(status_);
}

void CustomerOperation::markCancelledPendingDebitNote() {
    if (status_ != CustomerOperationStatus::InProgress) {
        throw std::logic_error(
            "markCancelledPendingDebitNote is only allowed from InProgress.");
    }
    status_ = CustomerOperationStatus::CancelledPendingDebitNote;
}

void CustomerOperation::markCompleted(std::string debitNoteId) {
    if (status_ != CustomerOperationStatus::InProgress) {
        throw std::logic_error("markCompleted is only allowed from InProgress.");
    }
    std::string validatedDebitNoteId = validateNonBlankId(debitNoteId, "debitNoteId");
    
    issuedDebitNoteId_ = std::move(validatedDebitNoteId);
    status_ = CustomerOperationStatus::Completed;
}

void CustomerOperation::markCancelled(std::string debitNoteId) {
    if (status_ != CustomerOperationStatus::CancelledPendingDebitNote) {
        throw std::logic_error(
            "markCancelled is only allowed from CancelledPendingDebitNote.");
    }
    std::string validatedDebitNoteId = validateNonBlankId(debitNoteId, "debitNoteId");
    
    issuedDebitNoteId_ = std::move(validatedDebitNoteId);
    status_ = CustomerOperationStatus::Cancelled;
}

bool CustomerOperation::operator==(const CustomerOperation& other) const noexcept {
    return bookingId_ == other.bookingId_;
}

bool CustomerOperation::operator!=(const CustomerOperation& other) const noexcept {
    return !(*this == other);
}

} // namespace logistics
