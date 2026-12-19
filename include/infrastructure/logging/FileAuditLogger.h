#pragma once

#include "domain/interfaces/IAuditLogger.h"

#include <string>
#include <vector>

namespace logistics {

// Infrastructure: FileAuditLogger
// Invariants (P1/P3 — D2 C-48, EC-17, RAII):
// - filePath_ không được rỗng hoặc chỉ chứa khoảng trắng.
// - Chỉ mở tệp ở chế độ std::ios::app khi ghi để tuyệt đối không ghi đè hay xóa lịch sử cũ.
// - Mọi luồng std::ofstream / std::ifstream là đối tượng cục bộ theo RAII, tự đóng khi
//   ra khỏi phạm vi kể cả khi có ngoại lệ.
// - Nếu mở tệp, ghi hoặc flush thất bại, append() trả về false và bảo toàn dữ liệu đã lưu.
class FileAuditLogger final : public IAuditLogger {
public:
    explicit FileAuditLogger(std::string filePath);

    bool append(const AuditLogEntry& entry) override;
    std::vector<AuditLogEntry> readAll() const override;
    std::vector<AuditLogEntry> findByCorrelationId(const std::string& correlationId) const override;
    std::vector<AuditLogEntry> findByObjectId(const std::string& objectId) const override;

    const std::string& filePath() const noexcept;

private:
    std::string filePath_;
};

} // namespace logistics
