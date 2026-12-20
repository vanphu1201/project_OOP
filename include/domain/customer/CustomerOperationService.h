#pragma once

#include "domain/audit/AuditLog.h"
#include "domain/audit/AuditLogEntry.h"
#include "domain/customer/CustomerOperation.h"
#include "domain/interfaces/IDataRepository.h"

#include <optional>
#include <string>

namespace logistics {

// Tập trạng thái kết quả đồng bộ tự động CustomerOperation (C1-11, C1-14..C1-21, EC1-10, EC1-15).
enum class CustomerOperationSyncStatus {
    Succeeded,
    Unauthorized,
    NoActiveTransaction,
    InvalidInput,
    DataInconsistency,
    InvalidStateTransition
};

// Value Object: CustomerOperationSyncResult
// Invariants:
// - Constructor private; chỉ khởi tạo qua static factory methods.
// - Khi Succeeded: luôn có operation_ và auditChange_ (bản chụp trước/sau để Service ngoài cùng
//   ghi chung một AuditLogEntry thống nhất theo C1-18..C1-21).
// - Khi thất bại: operation_ và auditChange_ rỗng, message_ khác rỗng sau trim để Service ngoài
//   cùng chủ động rollback() và ghi lý do từ chối.
class CustomerOperationSyncResult {
public:
    static CustomerOperationSyncResult success(CustomerOperation operation,
                                               AffectedObjectChange auditChange,
                                               std::string message);

    static CustomerOperationSyncResult failure(CustomerOperationSyncStatus status,
                                               std::string message);

    bool succeeded() const noexcept;
    CustomerOperationSyncStatus status() const noexcept;
    const std::optional<CustomerOperation>& operation() const noexcept;
    const std::optional<AffectedObjectChange>& auditChange() const noexcept;
    const std::string& message() const noexcept;

private:
    CustomerOperationSyncResult(CustomerOperationSyncStatus status,
                                std::optional<CustomerOperation> operation,
                                std::optional<AffectedObjectChange> auditChange,
                                std::string message);

    CustomerOperationSyncStatus status_;
    std::optional<CustomerOperation> operation_;
    std::optional<AffectedObjectChange> auditChange_;
    std::string message_;
};

// Service: CustomerOperationService (Domain Core — D2/D3 mục 11)
// Invariants:
// - Phụ thuộc quan sát (không sở hữu): IDataRepository& và AuditLog&.
// - Cấm Copy/Move (= delete) để duy trì tham chiếu dịch vụ ổn định.
// - Không cung cấp API tạo/sửa/xóa thủ công cho người dùng (C1-11); chỉ gồm đúng 3 điểm chạm tự động.
// - Bắt buộc kiểm tra repository_.isInTransaction() == true trước khi ghi; tuyệt đối không tự mở,
//   commit hoặc rollback giao dịch lồng nhau (C1-18..C1-21).
// - Đối chiếu chỉ đọc toàn bộ chuỗi liên kết Customer - Booking - Shipment - DebitNote (EC1-15);
//   chỉ tiếp nhận DebitNote đã phát hành thành công (C1-16, EC1-10).
// - Trả bản chụp trước/sau (AffectedObjectChange) cho Service ngoài cùng ghi chung một AuditLogEntry;
//   khi bị từ chối ở tiền điều kiện (Unauthorized / NoActiveTransaction) thì ghi nhận vào AuditLog.
class CustomerOperationService {
public:
    CustomerOperationService(IDataRepository& repository, AuditLog& auditLog) noexcept;

    CustomerOperationService(const CustomerOperationService&) = delete;
    CustomerOperationService& operator=(const CustomerOperationService&) = delete;
    CustomerOperationService(CustomerOperationService&&) = delete;
    CustomerOperationService& operator=(CustomerOperationService&&) = delete;

    // Điểm chạm 1 (NVDH): tự động tạo bản ghi CustomerOperation (InProgress) khi Booking + Shipment vừa được tạo.
    CustomerOperationSyncResult recordOnBookingCreated(
        const std::string& rawRoleCode,
        const std::string& customerId,
        const std::string& bookingId,
        const std::string& correlationId = "SYNC_CUSTOMER_OPERATION_CREATED");

    // Điểm chạm 2 (NVDH): tự động chuyển InProgress -> CancelledPendingDebitNote khi Booking + Shipment bị hủy.
    CustomerOperationSyncResult updateOnBookingCancelled(
        const std::string& rawRoleCode,
        const std::string& bookingId,
        const std::string& correlationId = "SYNC_CUSTOMER_OPERATION_CANCELLED");

    // Điểm chạm 3 (NVCT): tự động chuyển sang Completed hoặc Cancelled khi DebitNote đã phát hành thành công.
    CustomerOperationSyncResult updateOnDebitNoteIssued(
        const std::string& rawRoleCode,
        const std::string& bookingId,
        const std::string& issuedDebitNoteId,
        const std::string& correlationId = "SYNC_CUSTOMER_OPERATION_DEBIT_NOTE_ISSUED");

private:
    IDataRepository& repository_;
    AuditLog& auditLog_;
};

} // namespace logistics
