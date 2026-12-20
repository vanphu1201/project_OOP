#include "domain/customer/CustomerOperationQueryService.h"

#include "domain/audit/AuditLogEntry.h"
#include "domain/booking/Booking.h"
#include "domain/booking/BookingStatus.h"
#include "domain/booking/Shipment.h"
#include "domain/booking/ShipmentStatus.h"
#include "domain/common/Role.h"
#include "domain/common/StringUtils.h"
#include "domain/customer/Customer.h"
#include "domain/customer/CustomerOperation.h"
#include "domain/customer/CustomerOperationView.h"
#include "domain/documents/DebitNote.h"

#include <algorithm>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

namespace logistics {

namespace {

constexpr const char* kOpQueryCustomerOperations = "QUERY_CUSTOMER_OPERATIONS";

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

bool isCrossFieldConsistent(CustomerOperationStatus operationStatus,
                            ShipmentStatus shipmentStatus,
                            const std::optional<std::string>& issuedDebitNoteId) noexcept {
    switch (operationStatus) {
        case CustomerOperationStatus::InProgress:
            return !issuedDebitNoteId.has_value() && shipmentStatus != ShipmentStatus::Cancelled;
        case CustomerOperationStatus::CancelledPendingDebitNote:
            return !issuedDebitNoteId.has_value() && shipmentStatus == ShipmentStatus::Cancelled;
        case CustomerOperationStatus::Completed:
            return issuedDebitNoteId.has_value() && shipmentStatus == ShipmentStatus::Completed;
        case CustomerOperationStatus::Cancelled:
            return issuedDebitNoteId.has_value() && shipmentStatus == ShipmentStatus::Cancelled;
    }
    return false;
}

CustomerOperationQueryResult rejectUnauthorized(AuditLog& auditLog,
                                                const std::string& rawRoleCode,
                                                const std::string& customerId,
                                                const std::string& correlationId,
                                                const std::string& reason) {
    const bool logged = auditLog.recordFailure(
        rawRoleCode,
        kOpQueryCustomerOperations,
        correlationId,
        {AffectedObjectChange("Customer", safeAuditObjectId(customerId), "", "")},
        reason);
    const std::string finalReason = logged
        ? reason
        : reason + " (audit logging failed - EC-17)";
    return CustomerOperationQueryResult::unauthorized(finalReason);
}

CustomerOperationQueryResult rejectInvalidFilter(AuditLog& auditLog,
                                                 Role role,
                                                 const std::string& customerId,
                                                 const std::string& correlationId,
                                                 const std::string& reason) {
    const bool logged = auditLog.recordFailure(
        roleToString(role),
        kOpQueryCustomerOperations,
        correlationId,
        {AffectedObjectChange("Customer", safeAuditObjectId(customerId), "", "")},
        reason);
    const std::string finalReason = logged
        ? reason
        : reason + " (audit logging failed - EC-17)";
    return CustomerOperationQueryResult::invalidFilterStatus(finalReason);
}

} // namespace

CustomerOperationQueryService::CustomerOperationQueryService(const IDataRepository& repository,
                                                             AuditLog& auditLog) noexcept
    : repository_(repository),
      auditLog_(auditLog) {}

CustomerOperationQueryResult CustomerOperationQueryService::queryByCustomerId(
    const std::string& rawRoleCode,
    const std::string& customerId,
    std::optional<CustomerOperationStatus> statusFilter,
    const std::string& correlationId) const {
    const std::string cleanCorrelationId = text::requireNonBlank(correlationId, "correlationId");

    // 1. Kiểm tra vai trò ngay đầu hàm (C1-25, C1-26): chỉ NVDH hoặc NVCT được tra cứu.
    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        return rejectUnauthorized(
            auditLog_,
            rawRoleCode,
            customerId,
            cleanCorrelationId,
            "Invalid or missing role code; only NVDH or NVCT may query customer operations.");
    }

    // 2. Kiểm tra bộ lọc CustomerOperationStatus ngay đầu hàm (EC1-13).
    if (statusFilter.has_value() && !isValidCustomerOperationStatus(*statusFilter)) {
        return rejectInvalidFilter(
            auditLog_,
            *parsedRole,
            customerId,
            cleanCorrelationId,
            "Invalid CustomerOperationStatus filter value.");
    }

    return executeVerifiedQuery(customerId, statusFilter);
}

CustomerOperationQueryResult CustomerOperationQueryService::queryByCustomerId(
    const std::string& rawRoleCode,
    const std::string& customerId,
    std::string_view rawStatusFilter,
    const std::string& correlationId) const {
    const std::string cleanCorrelationId = text::requireNonBlank(correlationId, "correlationId");

    // 1. Kiểm tra vai trò ngay đầu hàm (C1-25, C1-26).
    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        return rejectUnauthorized(
            auditLog_,
            rawRoleCode,
            customerId,
            cleanCorrelationId,
            "Invalid or missing role code; only NVDH or NVCT may query customer operations.");
    }

    // 2. Phân tích và kiểm tra chặt chuỗi trạng thái bộ lọc theo tập đóng 4 hằng (EC1-13).
    const std::optional<CustomerOperationStatus> parsedStatus =
        parseCustomerOperationStatus(rawStatusFilter);
    if (!parsedStatus.has_value()) {
        return rejectInvalidFilter(
            auditLog_,
            *parsedRole,
            customerId,
            cleanCorrelationId,
            "Invalid CustomerOperationStatus filter code: '" + std::string(rawStatusFilter) + "'.");
    }

    return executeVerifiedQuery(customerId, parsedStatus);
}

CustomerOperationQueryResult CustomerOperationQueryService::executeVerifiedQuery(
    const std::string& customerId,
    std::optional<CustomerOperationStatus> statusFilter) const {
    // 3. Tra cứu khách hàng; phân biệt rõ CustomerNotFound (EC1-5) với EmptyOperations (EC1-14).
    const std::optional<std::string> cleanCustomerId = tryNormalizeIdentifier(customerId);
    if (!cleanCustomerId.has_value()) {
        return CustomerOperationQueryResult::customerNotFound(
            "Customer not found for blank or invalid customerId.");
    }

    const Customer* customerPtr = repository_.findCustomerById(*cleanCustomerId);
    if (customerPtr == nullptr) {
        return CustomerOperationQueryResult::customerNotFound(
            "Customer not found: " + *cleanCustomerId);
    }

    const Customer customerProfile = *customerPtr;

    // 4. Đối chiếu chiều Booking -> CustomerOperation thuộc khách hàng này (EC1-15).
    for (const Booking* booking : repository_.getAllBookings()) {
        if (booking == nullptr || booking->getCustomerId() != *cleanCustomerId) {
            continue;
        }
        const CustomerOperation* linkedOp =
            repository_.findCustomerOperationById(booking->getBookingId());
        if (linkedOp == nullptr) {
            return CustomerOperationQueryResult::dataInconsistency(
                "Booking " + booking->getBookingId() +
                " belongs to customer " + *cleanCustomerId +
                " but has no corresponding CustomerOperation.");
        }
        if (linkedOp->getCustomerId() != *cleanCustomerId) {
            return CustomerOperationQueryResult::dataInconsistency(
                "CustomerOperation " + booking->getBookingId() +
                " customerId mismatches Booking customerId.");
        }
    }

    // Chỉ mục cục bộ các DebitNote đã phát hành theo shipmentId (lưu theo giá trị chuỗi, không giữ con trỏ).
    std::unordered_map<std::string, std::vector<std::string>> issuedDebitNotesByShipment;
    for (const DebitNote* dn : repository_.getAllDebitNotes()) {
        if (dn != nullptr && dn->isIssued()) {
            issuedDebitNotesByShipment[dn->shipmentId()].push_back(dn->debitNoteId());
        }
    }

    // 5. Đối chiếu toàn bộ chuỗi CustomerOperation -> Booking -> Shipment -> DebitNote (EC1-12, EC1-15..EC1-17).
    std::size_t totalCustomerOperations = 0;
    std::vector<CustomerOperationView> matchedViews;

    for (const CustomerOperation* op : repository_.getAllCustomerOperations()) {
        if (op == nullptr || op->getCustomerId() != *cleanCustomerId) {
            continue;
        }
        ++totalCustomerOperations;

        const std::string& bookingId = op->getBookingId();

        // 5.1 Kiểm tra Booking tương ứng.
        const Booking* booking = repository_.findBookingById(bookingId);
        if (booking == nullptr) {
            return CustomerOperationQueryResult::dataInconsistency(
                "CustomerOperation references missing Booking: " + bookingId);
        }
        if (booking->getCustomerId() != *cleanCustomerId) {
            return CustomerOperationQueryResult::dataInconsistency(
                "Booking " + bookingId + " customerId mismatches CustomerOperation customerId.");
        }

        // 5.2 Kiểm tra Shipment tương ứng (đọc trực tiếp trạng thái mới nhất; không phụ thuộc Container — EC1-12, EC1-17).
        const Shipment* shipment = repository_.findShipmentById(bookingId);
        if (shipment == nullptr) {
            return CustomerOperationQueryResult::dataInconsistency(
                "Booking " + bookingId + " is missing corresponding Shipment.");
        }
        if (shipment->getShipmentId() != bookingId ||
            shipment->getShippingLineId() != booking->getShippingLineId() ||
            shipment->getRouteId() != booking->getRouteId()) {
            return CustomerOperationQueryResult::dataInconsistency(
                "Shipment " + bookingId + " identity or transport metadata mismatches Booking.");
        }

        // 5.3 Nhất quán giữa BookingStatus và ShipmentStatus.
        const bool bookingCancelled = (booking->getStatus() == BookingStatus::Cancelled);
        const bool shipmentCancelled = (shipment->getStatus() == ShipmentStatus::Cancelled);
        if (bookingCancelled != shipmentCancelled) {
            return CustomerOperationQueryResult::dataInconsistency(
                "BookingStatus and ShipmentStatus are inconsistent for bookingId: " + bookingId);
        }

        // 5.4 Nhất quán chéo giữa (operationStatus, shipmentStatus, issuedDebitNoteId).
        if (!isValidCustomerOperationStatus(op->getStatus()) ||
            !isValidShipmentStatus(shipment->getStatus()) ||
            !isCrossFieldConsistent(op->getStatus(),
                                    shipment->getStatus(),
                                    op->getIssuedDebitNoteId())) {
            return CustomerOperationQueryResult::dataInconsistency(
                "Cross-field status inconsistency between CustomerOperation and Shipment for bookingId: " +
                bookingId);
        }

        // 5.5 Đối chiếu DebitNote (EC1-15, EC1-16, C1-16, EC1-10).
        const auto issuedIt = issuedDebitNotesByShipment.find(bookingId);
        if (op->getIssuedDebitNoteId().has_value()) {
            const std::string& debitNoteId = *op->getIssuedDebitNoteId();
            const DebitNote* dn = repository_.findDebitNoteById(debitNoteId);
            if (dn == nullptr) {
                // EC1-16: trả DataInconsistency, tuyệt đối không tự xóa mã trên bản ghi gốc.
                return CustomerOperationQueryResult::dataInconsistency(
                    "CustomerOperation " + bookingId +
                    " references missing DebitNote: " + debitNoteId);
            }
            if (!dn->isIssued()) {
                return CustomerOperationQueryResult::dataInconsistency(
                    "CustomerOperation " + bookingId +
                    " references a non-issued DebitNote: " + debitNoteId);
            }
            if (dn->shipmentId() != bookingId) {
                return CustomerOperationQueryResult::dataInconsistency(
                    "DebitNote " + debitNoteId +
                    " shipmentId mismatches bookingId: " + bookingId);
            }
            if (issuedIt == issuedDebitNotesByShipment.end() || issuedIt->second.size() != 1) {
                return CustomerOperationQueryResult::dataInconsistency(
                    "Multiple Issued DebitNotes found for bookingId: " + bookingId);
            }
        } else {
            // Draft DebitNote được phép tồn tại khi chưa phát hành (EC1-10),
            // nhưng nếu đã có Issued DebitNote thì dữ liệu bị lệch đồng bộ (EC1-15).
            if (issuedIt != issuedDebitNotesByShipment.end() && !issuedIt->second.empty()) {
                return CustomerOperationQueryResult::dataInconsistency(
                    "Issued DebitNote exists for bookingId " + bookingId +
                    " but CustomerOperation has no issuedDebitNoteId.");
            }
        }

        // 5.6 Dựng Value Object CustomerOperationView (sao chép theo giá trị).
        try {
            CustomerOperationView view(bookingId,
                                       booking->getBookingDate(),
                                       booking->getCargoItems(),
                                       shipment->getStatus(),
                                       op->getStatus(),
                                       op->getIssuedDebitNoteId());

            if (!statusFilter.has_value() || op->getStatus() == *statusFilter) {
                matchedViews.push_back(std::move(view));
            }
        } catch (const std::invalid_argument& ex) {
            return CustomerOperationQueryResult::dataInconsistency(
                "Failed to build CustomerOperationView for bookingId " + bookingId +
                ": " + ex.what());
        }
    }

    // 6. Sắp xếp xác định theo (bookingDate, bookingId) tăng dần.
    std::sort(matchedViews.begin(),
              matchedViews.end(),
              [](const CustomerOperationView& lhs, const CustomerOperationView& rhs) {
                  if (lhs.getBookingDate() != rhs.getBookingDate()) {
                      return lhs.getBookingDate() < rhs.getBookingDate();
                  }
                  return lhs.getBookingId() < rhs.getBookingId();
              });

    // 7. Trả EmptyOperations kèm customerProfile (EC1-14) hoặc Found.
    if (matchedViews.empty()) {
        if (totalCustomerOperations == 0) {
            return CustomerOperationQueryResult::emptyOperations(
                customerProfile,
                "Customer has no operations.");
        }
        return CustomerOperationQueryResult::emptyOperations(
            customerProfile,
            "Customer has no operations matching status filter: " +
                std::string(toString(*statusFilter)) + ".");
    }

    return CustomerOperationQueryResult::found(customerProfile, std::move(matchedViews));
}

} // namespace logistics
