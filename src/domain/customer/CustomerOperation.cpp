#include "domain/customer/CustomerOperation.h"

#include "domain/common/StringUtils.h"

#include <stdexcept>
#include <utility>

namespace logistics {

CustomerOperation::CustomerOperation(std::string customerId, std::string bookingId)
    : customerId_(text::requireIdentifier(customerId, "customerId")),
      bookingId_(text::requireIdentifier(bookingId, "bookingId")),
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
    std::string validatedDebitNoteId = text::requireIdentifier(debitNoteId, "debitNoteId");
    
    issuedDebitNoteId_ = std::move(validatedDebitNoteId);
    status_ = CustomerOperationStatus::Completed;
}

void CustomerOperation::markCancelled(std::string debitNoteId) {
    if (status_ != CustomerOperationStatus::CancelledPendingDebitNote) {
        throw std::logic_error(
            "markCancelled is only allowed from CancelledPendingDebitNote.");
    }
    std::string validatedDebitNoteId = text::requireIdentifier(debitNoteId, "debitNoteId");
    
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
