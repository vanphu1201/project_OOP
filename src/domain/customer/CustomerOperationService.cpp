#include "domain/customer/CustomerOperationService.h"

#include "domain/booking/Booking.h"
#include "domain/booking/BookingStatus.h"
#include "domain/booking/Shipment.h"
#include "domain/booking/ShipmentStatus.h"
#include "domain/common/Role.h"
#include "domain/common/StringUtils.h"
#include "domain/customer/Customer.h"
#include "domain/customer/CustomerOperationStatus.h"
#include "domain/documents/DebitNote.h"

#include <stdexcept>
#include <utility>
#include <vector>

namespace logistics {

namespace {

constexpr const char* kOpSyncCreated = "SYNC_CUSTOMER_OPERATION_CREATED";
constexpr const char* kOpSyncCancelled = "SYNC_CUSTOMER_OPERATION_CANCELLED";
constexpr const char* kOpSyncDebitNoteIssued = "SYNC_CUSTOMER_OPERATION_DEBIT_NOTE_ISSUED";

std::string safeAuditObjectId(const std::string& candidate) {
    const std::string trimmed = text::trimAscii(candidate);
    return trimmed.empty() ? "UNKNOWN" : trimmed;
}

std::optional<std::string> tryNormalizeIdentifier(const std::string& value) {
    const std::string trimmed = text::trimAscii(value);
    if (trimmed.empty()) {
        return std::nullopt;
    }
    for (char ch : trimmed) {
        if (text::isAsciiWhitespace(ch)) {
            return std::nullopt;
        }
    }
    return trimmed;
}

std::string snapshotOperation(const CustomerOperation& op) {
    return "customerId=" + op.getCustomerId()
         + ";bookingId=" + op.getBookingId()
         + ";status=" + std::string(toString(op.getStatus()))
         + ";issuedDebitNoteId="
         + (op.getIssuedDebitNoteId().has_value() ? *op.getIssuedDebitNoteId() : "NONE");
}

bool hasAnyIssuedDebitNoteForShipment(const IDataRepository& repository,
                                      const std::string& shipmentId,
                                      const std::string* allowedDebitNoteId = nullptr) {
    for (const DebitNote* dn : repository.getAllDebitNotes()) {
        if (dn == nullptr || !dn->isIssued() || dn->shipmentId() != shipmentId) {
            continue;
        }
        if (allowedDebitNoteId != nullptr && dn->debitNoteId() == *allowedDebitNoteId) {
            continue;
        }
        return true;
    }
    return false;
}

CustomerOperationSyncResult rejectPreconditionWithAudit(
    AuditLog& auditLog,
    const std::string& rawRoleCode,
    const std::string& operationType,
    const std::string& correlationId,
    const std::string& objectId,
    CustomerOperationSyncStatus status,
    const std::string& reason) {
    const bool logged = auditLog.recordFailure(
        rawRoleCode,
        operationType,
        correlationId,
        {AffectedObjectChange("CustomerOperation", safeAuditObjectId(objectId), "", "")},
        reason);
    const std::string finalMessage = logged
        ? reason
        : reason + " (audit logging failed - EC-17)";
    return CustomerOperationSyncResult::failure(status, finalMessage);
}

} // namespace

// --- CustomerOperationSyncResult ---

CustomerOperationSyncResult::CustomerOperationSyncResult(
    CustomerOperationSyncStatus status,
    std::optional<CustomerOperation> operation,
    std::optional<AffectedObjectChange> auditChange,
    std::string message)
    : status_(status),
      operation_(std::move(operation)),
      auditChange_(std::move(auditChange)),
      message_(std::move(message)) {}

CustomerOperationSyncResult CustomerOperationSyncResult::success(
    CustomerOperation operation,
    AffectedObjectChange auditChange,
    std::string message) {
    std::string validatedMessage = text::requireNonBlank(message, "message");
    return CustomerOperationSyncResult(CustomerOperationSyncStatus::Succeeded,
                                       std::move(operation),
                                       std::move(auditChange),
                                       std::move(validatedMessage));
}

CustomerOperationSyncResult CustomerOperationSyncResult::failure(
    CustomerOperationSyncStatus status,
    std::string message) {
    if (status == CustomerOperationSyncStatus::Succeeded) {
        throw std::invalid_argument(
            "CustomerOperationSyncResult::failure cannot use Succeeded status.");
    }
    std::string validatedMessage = text::requireNonBlank(message, "message");
    return CustomerOperationSyncResult(status,
                                       std::nullopt,
                                       std::nullopt,
                                       std::move(validatedMessage));
}

bool CustomerOperationSyncResult::succeeded() const noexcept {
    return status_ == CustomerOperationSyncStatus::Succeeded;
}

CustomerOperationSyncStatus CustomerOperationSyncResult::status() const noexcept {
    return status_;
}

const std::optional<CustomerOperation>& CustomerOperationSyncResult::operation() const noexcept {
    return operation_;
}

const std::optional<AffectedObjectChange>&
CustomerOperationSyncResult::auditChange() const noexcept {
    return auditChange_;
}

const std::string& CustomerOperationSyncResult::message() const noexcept {
    return message_;
}

// --- CustomerOperationService ---

CustomerOperationService::CustomerOperationService(IDataRepository& repository,
                                                   AuditLog& auditLog) noexcept
    : repository_(repository),
      auditLog_(auditLog) {}

CustomerOperationSyncResult CustomerOperationService::recordOnBookingCreated(
    const std::string& rawRoleCode,
    const std::string& customerId,
    const std::string& bookingId,
    const std::string& correlationId) {
    const std::string cleanCorrelationId = text::requireNonBlank(correlationId, "correlationId");

    // Chỉ NVDH được kích hoạt đồng bộ khi tạo Booking + Shipment.
    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        return rejectPreconditionWithAudit(
            auditLog_,
            rawRoleCode,
            kOpSyncCreated,
            cleanCorrelationId,
            bookingId,
            CustomerOperationSyncStatus::Unauthorized,
            "Invalid or missing role code.");
    }
    if (*parsedRole != Role::NVDH) {
        return rejectPreconditionWithAudit(
            auditLog_,
            roleToString(*parsedRole),
            kOpSyncCreated,
            cleanCorrelationId,
            bookingId,
            CustomerOperationSyncStatus::Unauthorized,
            "Only NVDH is authorized to record CustomerOperation on booking creation.");
    }

    // Bắt buộc chạy bên trong giao dịch ngoài cùng đang mở (C1-18..C1-21); không tự mở giao dịch lồng nhau.
    if (!repository_.isInTransaction()) {
        return rejectPreconditionWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpSyncCreated,
            cleanCorrelationId,
            bookingId,
            CustomerOperationSyncStatus::NoActiveTransaction,
            "recordOnBookingCreated requires an active outer repository transaction.");
    }

    const std::optional<std::string> cleanCustomerId = tryNormalizeIdentifier(customerId);
    if (!cleanCustomerId.has_value()) {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::InvalidInput,
            "customerId must not be empty or contain internal whitespace.");
    }

    const std::optional<std::string> cleanBookingId = tryNormalizeIdentifier(bookingId);
    if (!cleanBookingId.has_value()) {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::InvalidInput,
            "bookingId must not be empty or contain internal whitespace.");
    }

    // Đối chiếu chỉ đọc chuỗi liên kết Customer - Booking - Shipment (EC1-15).
    if (repository_.findCustomerById(*cleanCustomerId) == nullptr) {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::DataInconsistency,
            "Customer not found for CustomerOperation creation: " + *cleanCustomerId);
    }

    const Booking* booking = repository_.findBookingById(*cleanBookingId);
    if (booking == nullptr) {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::DataInconsistency,
            "Booking not found for CustomerOperation creation: " + *cleanBookingId);
    }
    if (booking->getCustomerId() != *cleanCustomerId) {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::DataInconsistency,
            "Booking customerId does not match requested customerId: " + *cleanBookingId);
    }
    if (booking->getStatus() != BookingStatus::Issued) {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::DataInconsistency,
            "Booking must be in Issued status when recording new CustomerOperation: " +
                *cleanBookingId);
    }

    const Shipment* shipment = repository_.findShipmentById(*cleanBookingId);
    if (shipment == nullptr) {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::DataInconsistency,
            "Shipment not found for CustomerOperation creation: " + *cleanBookingId);
    }
    if (shipment->getShipmentId() != *cleanBookingId ||
        shipment->getShippingLineId() != booking->getShippingLineId() ||
        shipment->getRouteId() != booking->getRouteId()) {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::DataInconsistency,
            "Shipment identity or transport metadata mismatches Booking: " + *cleanBookingId);
    }
    if (shipment->getStatus() != ShipmentStatus::BookingIssued) {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::DataInconsistency,
            "Shipment must be in BookingIssued status when recording new CustomerOperation: " +
                *cleanBookingId);
    }

    if (repository_.existsCustomerOperation(*cleanBookingId)) {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::DataInconsistency,
            "CustomerOperation already exists for bookingId: " + *cleanBookingId);
    }

    if (hasAnyIssuedDebitNoteForShipment(repository_, *cleanBookingId)) {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::DataInconsistency,
            "Issued DebitNote already exists for bookingId before CustomerOperation creation: " +
                *cleanBookingId);
    }

    CustomerOperation created(*cleanCustomerId, *cleanBookingId);
    repository_.saveCustomerOperation(created);

    AffectedObjectChange auditChange(
        "CustomerOperation",
        *cleanBookingId,
        "",
        snapshotOperation(created));

    return CustomerOperationSyncResult::success(
        std::move(created),
        std::move(auditChange),
        "CustomerOperation recorded on booking creation.");
}

CustomerOperationSyncResult CustomerOperationService::updateOnBookingCancelled(
    const std::string& rawRoleCode,
    const std::string& bookingId,
    const std::string& correlationId) {
    const std::string cleanCorrelationId = text::requireNonBlank(correlationId, "correlationId");

    // Chỉ NVDH được kích hoạt đồng bộ khi hủy Booking + Shipment.
    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        return rejectPreconditionWithAudit(
            auditLog_,
            rawRoleCode,
            kOpSyncCancelled,
            cleanCorrelationId,
            bookingId,
            CustomerOperationSyncStatus::Unauthorized,
            "Invalid or missing role code.");
    }
    if (*parsedRole != Role::NVDH) {
        return rejectPreconditionWithAudit(
            auditLog_,
            roleToString(*parsedRole),
            kOpSyncCancelled,
            cleanCorrelationId,
            bookingId,
            CustomerOperationSyncStatus::Unauthorized,
            "Only NVDH is authorized to update CustomerOperation on booking cancellation.");
    }

    // Bắt buộc chạy bên trong giao dịch ngoài cùng đang mở (C1-18..C1-21).
    if (!repository_.isInTransaction()) {
        return rejectPreconditionWithAudit(
            auditLog_,
            roleToString(Role::NVDH),
            kOpSyncCancelled,
            cleanCorrelationId,
            bookingId,
            CustomerOperationSyncStatus::NoActiveTransaction,
            "updateOnBookingCancelled requires an active outer repository transaction.");
    }

    const std::optional<std::string> cleanBookingId = tryNormalizeIdentifier(bookingId);
    if (!cleanBookingId.has_value()) {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::InvalidInput,
            "bookingId must not be empty or contain internal whitespace.");
    }

    const CustomerOperation* existingOp = repository_.findCustomerOperationById(*cleanBookingId);
    if (existingOp == nullptr) {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::DataInconsistency,
            "CustomerOperation not found for bookingId: " + *cleanBookingId);
    }

    const std::string& customerId = existingOp->getCustomerId();
    if (repository_.findCustomerById(customerId) == nullptr) {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::DataInconsistency,
            "Customer not found for CustomerOperation: " + customerId);
    }

    const Booking* booking = repository_.findBookingById(*cleanBookingId);
    if (booking == nullptr || booking->getCustomerId() != customerId) {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::DataInconsistency,
            "Booking missing or mismatched with CustomerOperation: " + *cleanBookingId);
    }
    if (booking->getStatus() != BookingStatus::Cancelled) {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::DataInconsistency,
            "Booking must be Cancelled before updating CustomerOperation to CancelledPendingDebitNote: " +
                *cleanBookingId);
    }

    const Shipment* shipment = repository_.findShipmentById(*cleanBookingId);
    if (shipment == nullptr ||
        shipment->getShipmentId() != *cleanBookingId ||
        shipment->getShippingLineId() != booking->getShippingLineId() ||
        shipment->getRouteId() != booking->getRouteId()) {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::DataInconsistency,
            "Shipment missing or mismatched with Booking: " + *cleanBookingId);
    }
    if (shipment->getStatus() != ShipmentStatus::Cancelled) {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::DataInconsistency,
            "Shipment must be Cancelled before updating CustomerOperation to CancelledPendingDebitNote: " +
                *cleanBookingId);
    }

    if (hasAnyIssuedDebitNoteForShipment(repository_, *cleanBookingId)) {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::DataInconsistency,
            "Cannot transition to CancelledPendingDebitNote when an Issued DebitNote already exists: " +
                *cleanBookingId);
    }

    const std::string beforeSnap = snapshotOperation(*existingOp);
    CustomerOperation updated = *existingOp;
    try {
        updated.markCancelledPendingDebitNote();
    } catch (const std::logic_error& ex) {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::InvalidStateTransition,
            ex.what());
    }

    repository_.saveCustomerOperation(updated);

    AffectedObjectChange auditChange(
        "CustomerOperation",
        *cleanBookingId,
        beforeSnap,
        snapshotOperation(updated));

    return CustomerOperationSyncResult::success(
        std::move(updated),
        std::move(auditChange),
        "CustomerOperation transitioned to CancelledPendingDebitNote.");
}

CustomerOperationSyncResult CustomerOperationService::updateOnDebitNoteIssued(
    const std::string& rawRoleCode,
    const std::string& bookingId,
    const std::string& issuedDebitNoteId,
    const std::string& correlationId) {
    const std::string cleanCorrelationId = text::requireNonBlank(correlationId, "correlationId");

    // Chỉ NVCT phát hành DebitNote nên chỉ NVCT kích hoạt điểm chạm này.
    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        return rejectPreconditionWithAudit(
            auditLog_,
            rawRoleCode,
            kOpSyncDebitNoteIssued,
            cleanCorrelationId,
            bookingId,
            CustomerOperationSyncStatus::Unauthorized,
            "Invalid or missing role code.");
    }
    if (*parsedRole != Role::NVCT) {
        return rejectPreconditionWithAudit(
            auditLog_,
            roleToString(*parsedRole),
            kOpSyncDebitNoteIssued,
            cleanCorrelationId,
            bookingId,
            CustomerOperationSyncStatus::Unauthorized,
            "Only NVCT is authorized to update CustomerOperation on DebitNote issuance.");
    }

    // Bắt buộc chạy bên trong giao dịch ngoài cùng đang mở (C1-18..C1-21).
    if (!repository_.isInTransaction()) {
        return rejectPreconditionWithAudit(
            auditLog_,
            roleToString(Role::NVCT),
            kOpSyncDebitNoteIssued,
            cleanCorrelationId,
            bookingId,
            CustomerOperationSyncStatus::NoActiveTransaction,
            "updateOnDebitNoteIssued requires an active outer repository transaction.");
    }

    const std::optional<std::string> cleanBookingId = tryNormalizeIdentifier(bookingId);
    if (!cleanBookingId.has_value()) {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::InvalidInput,
            "bookingId must not be empty or contain internal whitespace.");
    }

    const std::optional<std::string> cleanDebitNoteId = tryNormalizeIdentifier(issuedDebitNoteId);
    if (!cleanDebitNoteId.has_value()) {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::InvalidInput,
            "issuedDebitNoteId must not be empty or contain internal whitespace.");
    }

    const CustomerOperation* existingOp = repository_.findCustomerOperationById(*cleanBookingId);
    if (existingOp == nullptr) {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::DataInconsistency,
            "CustomerOperation not found for bookingId: " + *cleanBookingId);
    }

    const std::string& customerId = existingOp->getCustomerId();
    if (repository_.findCustomerById(customerId) == nullptr) {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::DataInconsistency,
            "Customer not found for CustomerOperation: " + customerId);
    }

    const Booking* booking = repository_.findBookingById(*cleanBookingId);
    if (booking == nullptr || booking->getCustomerId() != customerId) {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::DataInconsistency,
            "Booking missing or mismatched with CustomerOperation: " + *cleanBookingId);
    }

    const Shipment* shipment = repository_.findShipmentById(*cleanBookingId);
    if (shipment == nullptr ||
        shipment->getShipmentId() != *cleanBookingId ||
        shipment->getShippingLineId() != booking->getShippingLineId() ||
        shipment->getRouteId() != booking->getRouteId()) {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::DataInconsistency,
            "Shipment missing or mismatched with Booking: " + *cleanBookingId);
    }

    // Chỉ tiếp nhận DebitNote tồn tại, ở trạng thái Issued và khớp shipmentId (C1-16, EC1-10, EC1-15).
    const DebitNote* debitNote = repository_.findDebitNoteById(*cleanDebitNoteId);
    if (debitNote == nullptr) {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::DataInconsistency,
            "Issued DebitNote not found in repository: " + *cleanDebitNoteId);
    }
    if (!debitNote->isIssued()) {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::DataInconsistency,
            "CustomerOperation only accepts an Issued DebitNote (Draft rejected): " +
                *cleanDebitNoteId);
    }
    if (debitNote->shipmentId() != *cleanBookingId) {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::DataInconsistency,
            "DebitNote shipmentId does not match bookingId: " + *cleanDebitNoteId);
    }
    if (hasAnyIssuedDebitNoteForShipment(repository_, *cleanBookingId, &(*cleanDebitNoteId))) {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::DataInconsistency,
            "Multiple Issued DebitNotes detected for shipmentId: " + *cleanBookingId);
    }

    // Bất biến hoàn toàn sau khi đạt trạng thái kết thúc (C1-17).
    if (existingOp->isTerminal()) {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::InvalidStateTransition,
            "CustomerOperation is already in a terminal state: " + *cleanBookingId);
    }

    const std::string beforeSnap = snapshotOperation(*existingOp);
    CustomerOperation updated = *existingOp;

    if (existingOp->getStatus() == CustomerOperationStatus::InProgress) {
        if (booking->getStatus() != BookingStatus::Issued ||
            shipment->getStatus() != ShipmentStatus::Completed) {
            return CustomerOperationSyncResult::failure(
                CustomerOperationSyncStatus::DataInconsistency,
                "InProgress CustomerOperation requires Issued Booking and Completed Shipment before marking Completed: " +
                    *cleanBookingId);
        }
        updated.markCompleted(*cleanDebitNoteId);
    } else if (existingOp->getStatus() == CustomerOperationStatus::CancelledPendingDebitNote) {
        if (booking->getStatus() != BookingStatus::Cancelled ||
            shipment->getStatus() != ShipmentStatus::Cancelled) {
            return CustomerOperationSyncResult::failure(
                CustomerOperationSyncStatus::DataInconsistency,
                "CancelledPendingDebitNote CustomerOperation requires Cancelled Booking and Cancelled Shipment before marking Cancelled: " +
                    *cleanBookingId);
        }
        updated.markCancelled(*cleanDebitNoteId);
    } else {
        return CustomerOperationSyncResult::failure(
            CustomerOperationSyncStatus::InvalidStateTransition,
            "Unsupported CustomerOperationStatus for DebitNote issuance transition.");
    }

    repository_.saveCustomerOperation(updated);

    AffectedObjectChange auditChange(
        "CustomerOperation",
        *cleanBookingId,
        beforeSnap,
        snapshotOperation(updated));

    return CustomerOperationSyncResult::success(
        std::move(updated),
        std::move(auditChange),
        "CustomerOperation updated on DebitNote issuance.");
}

} // namespace logistics
