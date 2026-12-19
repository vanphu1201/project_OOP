#pragma once

#include "domain/audit/AuditLogEntry.h"
#include "domain/common/Role.h"
#include "domain/interfaces/IAuditLogger.h"
#include "domain/interfaces/IClock.h"

#include <string>
#include <vector>

namespace logistics {

// Service: AuditLog (Domain Core)
// Invariants (P1/P2/P3 — D2 C-43..C-49, EC-17):
// - Mọi thời điểm ghi nhật ký đều lấy qua const IClock& (C-49), không gọi đồng hồ hệ điều hành.
// - Chỉ bổ sung bản ghi qua IAuditLogger&, không cung cấp thao tác sửa hoặc xóa (C-48).
// - Không xác nhận ghi thành công khi logger_.append() trả về false (EC-17).
// - Vô hiệu hóa Copy/Move (= delete) để duy trì một điểm điều phối thống nhất và bảo đảm
//   các tham chiếu đến AuditLog không bị mất hiệu lực.
// - Bên sở hữu (main() hoặc test) phải bảo đảm clock_ và logger_ sống lâu hơn AuditLog.
class AuditLog {
public:
    explicit AuditLog(const IClock& clock, IAuditLogger& logger);

    AuditLog(const AuditLog&) = delete;
    AuditLog& operator=(const AuditLog&) = delete;
    AuditLog(AuditLog&&) = delete;
    AuditLog& operator=(AuditLog&&) = delete;

    // Ghi nhận thao tác nghiệp vụ thành công; trả về false nếu lưu trữ thất bại (EC-17).
    bool recordSuccess(Role role,
                       const std::string& operationType,
                       const std::string& correlationId,
                       AuditActionKind actionKind,
                       std::vector<AffectedObjectChange> affectedObjects);

    // Ghi nhận thao tác nghiệp vụ thất bại/bị từ chối, bảo toàn rawRoleCode để truy vết (C-44, EC3 YCTC5).
    // Trả về false nếu lưu trữ thất bại (EC-17).
    bool recordFailure(const std::string& rawRoleCode,
                       const std::string& operationType,
                       const std::string& correlationId,
                       std::vector<AffectedObjectChange> affectedObjects,
                       const std::string& rejectionReason);

    // Truy xuất chỉ đọc lịch sử nhật ký.
    std::vector<AuditLogEntry> getAllEntries() const;
    std::vector<AuditLogEntry> findByCorrelationId(const std::string& correlationId) const;
    std::vector<AuditLogEntry> findByObjectId(const std::string& objectId) const;

private:
    const IClock& clock_;
    IAuditLogger& logger_;
};

} // namespace logistics
