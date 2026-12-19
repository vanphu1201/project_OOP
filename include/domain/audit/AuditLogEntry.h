#pragma once

#include "domain/common/DateTime.h"
#include "domain/common/Role.h"

#include <string>
#include <vector>

namespace logistics {

// Phân loại ngữ nghĩa của thao tác được ghi nhận trong nhật ký nghiệp vụ (D2 C-45..C-47).
enum class AuditActionKind {
    Create,
    Update,
    Delete,
    Replace,
    Reject
};

// Value Object: AffectedObjectChange
// Invariants (P1 — D2 C-44, C-45, C-46, C-47):
// - objectType_ và objectId_ không được rỗng hoặc chỉ chứa khoảng trắng
//   (kể cả khi đối tượng không tồn tại, vẫn phải lưu mã được yêu cầu theo C-46).
// - Dữ liệu là bản chụp giá trị độc lập với Entity, bất biến sau khởi tạo (không setter).
// - Tuân thủ Rule of Zero; so sánh bằng (==, !=) theo nội dung giá trị.
class AffectedObjectChange {
public:
    explicit AffectedObjectChange(std::string objectType,
                                  std::string objectId,
                                  std::string beforeValue,
                                  std::string afterValue);

    const std::string& objectType() const noexcept;
    const std::string& objectId() const noexcept;
    const std::string& beforeValue() const noexcept;
    const std::string& afterValue() const noexcept;

    bool operator==(const AffectedObjectChange& other) const noexcept;
    bool operator!=(const AffectedObjectChange& other) const noexcept;

private:
    std::string objectType_;
    std::string objectId_;
    std::string beforeValue_;
    std::string afterValue_;
};

// Value Object: AuditLogEntry (Domain Core)
// Invariants (P1 — D2 C-43..C-48, D3 P1/P3):
// - operationType_ và correlationId_ không được rỗng hoặc chỉ chứa khoảng trắng.
// - affectedObjects_ phải có ít nhất một phần tử.
// - Khi succeeded_ == true:
//     + roleCode_ phải là mã vai trò hợp lệ ("NVDH" hoặc "NVCT").
//     + rejectionReason_ phải rỗng (C-44).
//     + actionKind_ không được là AuditActionKind::Reject.
//     + Nếu actionKind_ == Create: mọi phần tử phải có beforeValue_ rỗng và afterValue_ không rỗng (C-45).
//     + Nếu actionKind_ == Delete: mọi phần tử phải có afterValue_ rỗng (D3 P1).
// - Khi succeeded_ == false:
//     + roleCode_ được phép rỗng hoặc sai mã để bảo toàn truy vết (C-44, EC3 YCTC5).
//     + rejectionReason_ không được rỗng hoặc chỉ chứa khoảng trắng (C-44).
//     + Mọi phần tử phải có beforeValue_ == afterValue_ (dữ liệu không đổi; nếu không tìm thấy
//       đối tượng thì cả hai cùng rỗng theo C-46).
// - Nội dung bất biến sau khởi tạo (C-48), tuân thủ Rule of Zero, so sánh bằng theo giá trị.
class AuditLogEntry {
public:
    explicit AuditLogEntry(std::string roleCode,
                           DateTime timestamp,
                           std::string operationType,
                           std::string correlationId,
                           AuditActionKind actionKind,
                           std::vector<AffectedObjectChange> affectedObjects,
                           bool succeeded,
                           std::string rejectionReason = "");

    const std::string& roleCode() const noexcept;
    const DateTime& timestamp() const noexcept;
    const std::string& operationType() const noexcept;
    const std::string& correlationId() const noexcept;
    AuditActionKind actionKind() const noexcept;
    const std::vector<AffectedObjectChange>& affectedObjects() const noexcept;
    bool succeeded() const noexcept;
    const std::string& rejectionReason() const noexcept;

    bool operator==(const AuditLogEntry& other) const noexcept;
    bool operator!=(const AuditLogEntry& other) const noexcept;

private:
    std::string roleCode_;
    DateTime timestamp_;
    std::string operationType_;
    std::string correlationId_;
    AuditActionKind actionKind_;
    std::vector<AffectedObjectChange> affectedObjects_;
    bool succeeded_;
    std::string rejectionReason_;
};

} // namespace logistics
