#pragma once

#include "domain/audit/AuditLogEntry.h"

#include <string>
#include <vector>

namespace logistics {

// Value Object: UndoResult (Domain Core)
// Invariants (P1/P3 — D2 C-44, C-46, YCTC5, D3 P1):
// - Khởi tạo bắt buộc qua hai Static Factory Method: success() và failure().
// - operationType_ không được rỗng hoặc chỉ chứa khoảng trắng.
// - affectedObjects_ phải có ít nhất một phần tử.
// - Khi thành công (succeeded_ == true): rejectionReason_ luôn rỗng.
// - Khi thất bại (succeeded_ == false): rejectionReason_ không rỗng hoặc toàn khoảng trắng;
//   mọi phần tử affectedObjects_ phải có beforeValue() == afterValue() (nếu không tìm thấy
//   đối tượng thì cả hai cùng rỗng theo C-46).
// - Bất biến sau khởi tạo (không setter), tuân thủ Rule of Zero, so sánh bằng theo giá trị.
class UndoResult {
public:
    static UndoResult success(std::string operationType,
                              std::vector<AffectedObjectChange> affectedObjects);

    static UndoResult failure(std::string operationType,
                              std::vector<AffectedObjectChange> affectedObjects,
                              std::string rejectionReason);

    bool succeeded() const noexcept;
    const std::string& operationType() const noexcept;
    const std::vector<AffectedObjectChange>& affectedObjects() const noexcept;
    const std::string& rejectionReason() const noexcept;

    bool operator==(const UndoResult& other) const noexcept;
    bool operator!=(const UndoResult& other) const noexcept;

private:
    UndoResult(bool succeeded,
               std::string operationType,
               std::vector<AffectedObjectChange> affectedObjects,
               std::string rejectionReason);

    bool succeeded_;
    std::string operationType_;
    std::vector<AffectedObjectChange> affectedObjects_;
    std::string rejectionReason_;
};

} // namespace logistics
