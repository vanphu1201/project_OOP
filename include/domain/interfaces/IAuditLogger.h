#pragma once

#include "domain/audit/AuditLogEntry.h"

#include <string>
#include <vector>

namespace logistics {

// Interface: IAuditLogger (Domain Core)
// Hợp đồng (P1/P2/P3/P5 — D2 C-48, EC-17):
// - Chỉ định nghĩa thao tác bổ sung (append) và truy xuất chỉ đọc.
// - Tuyệt đối không có phương thức sửa hoặc xóa bản ghi cũ (C-48).
// - Không phụ thuộc thư viện file hệ thống (<fstream>).
// - Virtual destructor bảo đảm hủy an toàn qua lớp cơ sở đa hình; vô hiệu hóa Copy/Move
//   để tránh slicing và bảo vệ tham chiếu IAuditLogger&.
class IAuditLogger {
public:
    virtual ~IAuditLogger() = default;

    IAuditLogger(const IAuditLogger&) = delete;
    IAuditLogger& operator=(const IAuditLogger&) = delete;
    IAuditLogger(IAuditLogger&&) = delete;
    IAuditLogger& operator=(IAuditLogger&&) = delete;

    // Bổ sung một bản ghi mới vào cuối nhật ký.
    // Trả về true nếu ghi và flush thành công; trả về false nếu gặp lỗi lưu trữ (EC-17).
    virtual bool append(const AuditLogEntry& entry) = 0;

    // Đọc toàn bộ bản ghi nhật ký đã lưu theo đúng thứ tự bổ sung.
    virtual std::vector<AuditLogEntry> readAll() const = 0;

    // Tra cứu các bản ghi theo mã liên kết nghiệp vụ (correlationId).
    virtual std::vector<AuditLogEntry> findByCorrelationId(const std::string& correlationId) const = 0;

    // Tra cứu các bản ghi có tác động đến đối tượng mang mã objectId.
    virtual std::vector<AuditLogEntry> findByObjectId(const std::string& objectId) const = 0;

protected:
    IAuditLogger() = default;
};

} // namespace logistics
