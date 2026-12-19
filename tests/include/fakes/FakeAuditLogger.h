#pragma once

#include "domain/interfaces/IAuditLogger.h"

#include <cstddef>
#include <string>
#include <vector>

namespace logistics {

// Test Fake: FakeAuditLogger
// Trách nhiệm:
// - Lưu trữ AuditLogEntry trong bộ nhớ RAM để kiểm thử cô lập AuditLog và các Service.
// - Hỗ trợ giả lập lỗi ghi nhật ký (EC-17) bằng setFailNextAppend / setAlwaysFailAppend.
class FakeAuditLogger final : public IAuditLogger {
public:
    FakeAuditLogger() = default;

    bool append(const AuditLogEntry& entry) override;
    std::vector<AuditLogEntry> readAll() const override;
    std::vector<AuditLogEntry> findByCorrelationId(const std::string& correlationId) const override;
    std::vector<AuditLogEntry> findByObjectId(const std::string& objectId) const override;

    void setFailNextAppend(bool fail) noexcept;
    void setAlwaysFailAppend(bool fail) noexcept;
    std::size_t entryCount() const noexcept;

private:
    std::vector<AuditLogEntry> entries_;
    bool failNextAppend_ = false;
    bool alwaysFailAppend_ = false;
};

} // namespace logistics
