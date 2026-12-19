#pragma once

#include "domain/audit/AuditLog.h"
#include "domain/common/Role.h"
#include "domain/interfaces/IDataRepository.h"
#include "domain/undo/IUndoableCommand.h"
#include "domain/undo/UndoResult.h"

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace logistics {

// Service: UndoService (Domain Core)
// Invariants (P1/P2/P3 — D2 YCTC5, EC1–EC3, C-41..C-49, EC-17, D3 P1/P3):
// - Duy trì hai ngăn xếp LIFO độc lập cho NVDH và NVCT trong phiên làm việc.
// - Sở hữu độc quyền các Command qua std::unique_ptr<IUndoableCommand>.
// - Chỉ tiếp nhận Command khác nullptr và khớp allowedRole() == role.
// - reserveCapacity() chuẩn bị dung lượng trước khi commit nghiệp vụ gốc để bước
//   registerCommand() sau commit không phát sinh lỗi cấp phát bộ nhớ.
// - Chỉ loại bỏ Command khỏi đỉnh ngăn xếp sau khi giao dịch hoàn tác được chốt thành công;
//   nếu thất bại hoặc ngoại lệ trước điểm chốt, TransactionScope tự rollback và giữ nguyên ngăn xếp.
// - Mọi lượt hoàn tác (thành công hoặc bị từ chối) đều ghi thêm bản ghi vào AuditLog (C-48).
// - Vô hiệu hóa Copy/Move (= delete) để bảo vệ quyền sở hữu duy nhất và tham chiếu ổn định.
class UndoService {
public:
    explicit UndoService(IDataRepository& repository, AuditLog& auditLog);

    UndoService(const UndoService&) = delete;
    UndoService& operator=(const UndoService&) = delete;
    UndoService(UndoService&&) = delete;
    UndoService& operator=(UndoService&&) = delete;

    // Dự phòng 1 ô bộ nhớ trước khi commit nghiệp vụ gốc (theo D3 P1).
    void reserveCapacity(Role role);

    // Đăng ký Command sau khi nghiệp vụ gốc đã chốt thành công.
    void registerCommand(Role role, std::unique_ptr<IUndoableCommand> command);

    // Hoàn tác thao tác gần nhất thuộc phạm vi vai trò rawRoleCode (LIFO).
    UndoResult undoLast(const std::string& rawRoleCode, const std::string& correlationId);

    std::size_t pendingCount(Role role) const noexcept;
    bool canUndo(Role role) const noexcept;

private:
    std::vector<std::unique_ptr<IUndoableCommand>>& stackFor(Role role) noexcept;
    const std::vector<std::unique_ptr<IUndoableCommand>>& stackFor(Role role) const noexcept;

    IDataRepository& repository_;
    AuditLog& auditLog_;
    std::vector<std::unique_ptr<IUndoableCommand>> nvdhStack_;
    std::vector<std::unique_ptr<IUndoableCommand>> nvctStack_;
};

} // namespace logistics
