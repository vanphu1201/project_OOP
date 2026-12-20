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
#include <unordered_set>
#include <utility>
#include <vector>

namespace logistics {

namespace {

constexpr const char* kOpQueryCustomerOperations = "QUERY_CUSTOMER_OPERATIONS";

std::string safeAuditObjectId(const std::string& candidate) {
    const std::string trimmed = text::trimAscii(candidate);
    return trimmed.empty() ? "UNKNOWN" : trimmed;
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

std::string snapshotCustomer(const Customer& customer) {
    return "customerId=" + customer.getCustomerId()
         + ";fullName=" + customer.getFullName()
         + ";phoneNumber=" + customer.getPhoneNumber();
}

std::string snapshotExistingCustomerOrEmpty(const IDataRepository& repository,
                                            const std::string& rawCustomerId) {
    const std::optional<std::string> cleanId = text::tryNormalizeIdentifier(rawCustomerId);
    if (!cleanId.has_value()) {
        return {};
    }
    const Customer* existing = repository.findCustomerById(*cleanId);
    return existing != nullptr ? snapshotCustomer(*existing) : std::string{};
}

CustomerOperationQueryResult rejectUnauthorized(AuditLog& auditLog,
                                                const IDataRepository& repository,
                                                const std::string& rawRoleCode,
                                                const std::string& customerId,
                                                const std::string& correlationId,
                                                const std::string& reason) {
    const std::string existingSnap = snapshotExistingCustomerOrEmpty(repository, customerId);
    bool logged = false;
    try {
        logged = auditLog.recordFailure(
            rawRoleCode,
            kOpQueryCustomerOperations,
            correlationId,
            {AffectedObjectChange("Customer", safeAuditObjectId(customerId), existingSnap, existingSnap)},
            reason);
    } catch (...) {
        logged = false;
    }
    const std::string finalReason = logged
        ? reason
        : reason + " (audit logging failed - EC-17)";
    return CustomerOperationQueryResult::unauthorized(finalReason);
}

CustomerOperationQueryResult rejectInvalidFilter(AuditLog& auditLog,
                                                 const IDataRepository& repository,
                                                 Role role,
                                                 const std::string& customerId,
                                                 const std::string& correlationId,
                                                 const std::string& reason) {
    const std::string existingSnap = snapshotExistingCustomerOrEmpty(repository, customerId);
    bool logged = false;
    try {
        logged = auditLog.recordFailure(
            roleToString(role),
            kOpQueryCustomerOperations,
            correlationId,
            {AffectedObjectChange("Customer", safeAuditObjectId(customerId), existingSnap, existingSnap)},
            reason);
    } catch (...) {
        logged = false;
    }
    const std::string finalReason = logged
        ? reason
        : reason + " (audit logging failed - EC-17)";
    return CustomerOperationQueryResult::invalidFilterStatus(finalReason);
}

// Ghi AuditLog an toàn (bọc try/catch) khi từ chối ghép dữ liệu bất nhất trong tra cứu (C1-26, EC1-15, EC1-16).
CustomerOperationQueryResult rejectDataInconsistency(AuditLog& auditLog,
                                                     Role role,
                                                     const std::string& customerId,
                                                     const std::string& customerSnapshot,
                                                     const std::string& correlationId,
                                                     const std::string& reason) {
    bool logged = false;
    try {
        logged = auditLog.recordFailure(
            roleToString(role),
            kOpQueryCustomerOperations,
            correlationId,
            {AffectedObjectChange("Customer", customerId, customerSnapshot, customerSnapshot)},
            reason);
    } catch (...) {
        logged = false;
    }
    const std::string finalReason = logged
        ? reason
        : reason + " (audit logging failed - EC-17)";
    return CustomerOperationQueryResult::dataInconsistency(finalReason);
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
            repository_,
            rawRoleCode,
            customerId,
            cleanCorrelationId,
            "Invalid or missing role code; only NVDH or NVCT may query customer operations.");
    }

    // 2. Kiểm tra bộ lọc CustomerOperationStatus ngay đầu hàm (EC1-13).
    if (statusFilter.has_value() && !isValidCustomerOperationStatus(*statusFilter)) {
        return rejectInvalidFilter(
            auditLog_,
            repository_,
            *parsedRole,
            customerId,
            cleanCorrelationId,
            "Invalid CustomerOperationStatus filter value.");
    }

    return executeVerifiedQuery(*parsedRole, customerId, statusFilter, cleanCorrelationId);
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
            repository_,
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
            repository_,
            *parsedRole,
            customerId,
            cleanCorrelationId,
            "Invalid CustomerOperationStatus filter code: '" + std::string(rawStatusFilter) + "'.");
    }

    return executeVerifiedQuery(*parsedRole, customerId, parsedStatus, cleanCorrelationId);
}

CustomerOperationQueryResult CustomerOperationQueryService::executeVerifiedQuery(
    Role role,
    const std::string& customerId,
    std::optional<CustomerOperationStatus> statusFilter,
    const std::string& correlationId) const {
    // 3. Tra cứu khách hàng; phân biệt rõ CustomerNotFound (EC1-5) với EmptyOperations (EC1-14).
    const std::optional<std::string> cleanCustomerId = text::tryNormalizeIdentifier(customerId);
    if (!cleanCustomerId.has_value()) {
        return CustomerOperationQueryResult::customerNotFound(
            "Customer not found for blank or invalid customerId.");
    }

    const Customer* customerPtr = repository_.findCustomerById(*cleanCustomerId);
    if (customerPtr == nullptr) {
        return CustomerOperationQueryResult::customerNotFound(
            "Customer not found: " + *cleanCustomerId);
    }

    Customer customerProfile = *customerPtr;
    const std::string customerSnap = snapshotCustomer(customerProfile);

    auto failInconsistency = [&](const std::string& reason) {
        return rejectDataInconsistency(
            auditLog_, role, *cleanCustomerId, customerSnap, correlationId, reason);
    };

    // 4. Đối chiếu chiều Booking -> CustomerOperation thuộc khách hàng này (EC1-15)
    //    và lập chỉ mục Booking của khách hàng theo khóa std::string an toàn (OPT-03).
    std::unordered_map<std::string, const Booking*> customerBookings;
    for (const Booking* booking : repository_.getAllBookings()) {
        if (booking == nullptr || booking->getCustomerId() != *cleanCustomerId) {
            continue;
        }
        const CustomerOperation* linkedOp =
            repository_.findCustomerOperationById(booking->getBookingId());
        if (linkedOp == nullptr) {
            return failInconsistency(
                "Booking " + booking->getBookingId() +
                " belongs to customer " + *cleanCustomerId +
                " but has no corresponding CustomerOperation.");
        }
        if (linkedOp->getCustomerId() != *cleanCustomerId) {
            return failInconsistency(
                "CustomerOperation " + booking->getBookingId() +
                " customerId mismatches Booking customerId.");
        }
        customerBookings.emplace(booking->getBookingId(), booking);
    }

    // Gom trước các CustomerOperation thuộc khách hàng để thoát sớm khi rỗng và chỉ lọc DebitNote liên quan (OPT-03).
    std::vector<const CustomerOperation*> customerOps;
    std::unordered_set<std::string> customerBookingIds;
    for (const CustomerOperation* op : repository_.getAllCustomerOperations()) {
        if (op == nullptr || op->getCustomerId() != *cleanCustomerId) {
            continue;
        }
        customerOps.push_back(op);
        customerBookingIds.insert(op->getBookingId());
    }

    if (customerOps.empty()) {
        return CustomerOperationQueryResult::emptyOperations(
            std::move(customerProfile),
            "Customer has no operations.");
    }

    // Chỉ mục cục bộ các DebitNote đã phát hành CHỈ cho các bookingId của khách hàng này (lưu theo giá trị chuỗi).
    std::unordered_map<std::string, std::vector<std::string>> issuedDebitNotesByShipment;
    for (const DebitNote* dn : repository_.getAllDebitNotes()) {
        if (dn != nullptr && dn->isIssued() &&
            customerBookingIds.find(dn->shipmentId()) != customerBookingIds.end()) {
            issuedDebitNotesByShipment[dn->shipmentId()].push_back(dn->debitNoteId());
        }
    }

    // 5. Đối chiếu toàn bộ chuỗi CustomerOperation -> Booking -> Shipment -> DebitNote (EC1-12, EC1-15..EC1-17).
    std::vector<CustomerOperationView> matchedViews;
    matchedViews.reserve(customerOps.size());

    for (const CustomerOperation* op : customerOps) {
        const std::string& bookingId = op->getBookingId();

        // 5.1 Kiểm tra Booking tương ứng (tái dùng chỉ mục customerBookings, fallback findBookingById để phân biệt lý do lỗi).
        const Booking* booking = nullptr;
        if (const auto bookingIt = customerBookings.find(bookingId);
            bookingIt != customerBookings.end()) {
            booking = bookingIt->second;
        } else {
            booking = repository_.findBookingById(bookingId);
        }
        if (booking == nullptr) {
            return failInconsistency(
                "CustomerOperation references missing Booking: " + bookingId);
        }
        if (booking->getCustomerId() != *cleanCustomerId) {
            return failInconsistency(
                "Booking " + bookingId + " customerId mismatches CustomerOperation customerId.");
        }

        // 5.2 Kiểm tra Shipment tương ứng (đọc trực tiếp trạng thái mới nhất; không phụ thuộc Container — EC1-12, EC1-17).
        const Shipment* shipment = repository_.findShipmentById(bookingId);
        if (shipment == nullptr) {
            return failInconsistency(
                "Booking " + bookingId + " is missing corresponding Shipment.");
        }
        if (shipment->getShipmentId() != bookingId ||
            shipment->getShippingLineId() != booking->getShippingLineId() ||
            shipment->getRouteId() != booking->getRouteId()) {
            return failInconsistency(
                "Shipment " + bookingId + " identity or transport metadata mismatches Booking.");
        }

        // 5.3 Nhất quán giữa BookingStatus và ShipmentStatus.
        const bool bookingCancelled = (booking->getStatus() == BookingStatus::Cancelled);
        const bool shipmentCancelled = (shipment->getStatus() == ShipmentStatus::Cancelled);
        if (bookingCancelled != shipmentCancelled) {
            return failInconsistency(
                "BookingStatus and ShipmentStatus are inconsistent for bookingId: " + bookingId);
        }

        // 5.4 Nhất quán chéo giữa (operationStatus, shipmentStatus, issuedDebitNoteId).
        if (!isValidCustomerOperationStatus(op->getStatus()) ||
            !isValidShipmentStatus(shipment->getStatus()) ||
            !isCrossFieldConsistent(op->getStatus(),
                                    shipment->getStatus(),
                                    op->getIssuedDebitNoteId())) {
            return failInconsistency(
                "Cross-field status inconsistency between CustomerOperation and Shipment for bookingId: " +
                bookingId);
        }

        // 5.5 Đối chiếu DebitNote (EC1-15, EC1-16, C1-16, EC1-10).
        const auto issuedIt = issuedDebitNotesByShipment.find(bookingId);
        if (op->getIssuedDebitNoteId().has_value()) {
            const std::string& debitNoteId = *op->getIssuedDebitNoteId();
            const DebitNote* dn = repository_.findDebitNoteById(debitNoteId);
            if (dn == nullptr) {
                // EC1-16: trả DataInconsistency + ghi AuditLog, tuyệt đối không tự xóa mã trên bản ghi gốc.
                return failInconsistency(
                    "CustomerOperation " + bookingId +
                    " references missing DebitNote: " + debitNoteId);
            }
            if (!dn->isIssued()) {
                return failInconsistency(
                    "CustomerOperation " + bookingId +
                    " references a non-issued DebitNote: " + debitNoteId);
            }
            if (dn->shipmentId() != bookingId) {
                return failInconsistency(
                    "DebitNote " + debitNoteId +
                    " shipmentId mismatches bookingId: " + bookingId);
            }
            if (issuedIt == issuedDebitNotesByShipment.end() || issuedIt->second.size() != 1) {
                return failInconsistency(
                    "Multiple Issued DebitNotes found for bookingId: " + bookingId);
            }
        } else {
            // Draft DebitNote được phép tồn tại khi chưa phát hành (EC1-10),
            // nhưng nếu đã có Issued DebitNote thì dữ liệu bị lệch đồng bộ (EC1-15).
            if (issuedIt != issuedDebitNotesByShipment.end() && !issuedIt->second.empty()) {
                return failInconsistency(
                    "Issued DebitNote exists for bookingId " + bookingId +
                    " but CustomerOperation has no issuedDebitNoteId.");
            }
        }

        // 5.6 Chỉ dựng Value Object CustomerOperationView (tránh copy vector<CargoItem> thừa) khi khớp bộ lọc (OPT-03).
        if (statusFilter.has_value() && op->getStatus() != *statusFilter) {
            continue;
        }
        try {
            matchedViews.emplace_back(bookingId,
                                      booking->getBookingDate(),
                                      booking->getCargoItems(),
                                      shipment->getStatus(),
                                      op->getStatus(),
                                      op->getIssuedDebitNoteId());
        } catch (const std::invalid_argument& ex) {
            return failInconsistency(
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
        return CustomerOperationQueryResult::emptyOperations(
            std::move(customerProfile),
            "Customer has no operations matching status filter: " +
                std::string(toString(*statusFilter)) + ".");
    }

    return CustomerOperationQueryResult::found(std::move(customerProfile), std::move(matchedViews));
}

} // namespace logistics
