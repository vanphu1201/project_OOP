#pragma once

#include "domain/audit/AuditLog.h"
#include "domain/interfaces/IClock.h"
#include "domain/undo/UndoService.h"
#include "infrastructure/clock/SimulatedClock.h"

#include <iostream>
#include <string>
#include <vector>

namespace logistics {

// Presentation: UndoAuditMenu (YCTC5 — Hoàn tác, Nhật ký nghiệp vụ & Đồng hồ)
// Invariants:
// - Chỉ chịu trách nhiệm nhập/xuất (I/O) qua std::istream / std::ostream và điều phối hiển thị.
// - Không chứa quy tắc nghiệp vụ hay tự kiểm tra phân quyền: truyền nguyên rawRoleCode sang
//   UndoService::undoLast() để Domain Core xử lý và bảo toàn truy vết Audit Log (C-44, EC3).
// - Không sở hữu dịch vụ cộng tác; bên sở hữu (main() hoặc test) phải bảo đảm undoService_,
//   auditLog_, clock_ và simulatedClock_ (nếu khác nullptr) sống lâu hơn menu.
// - simulatedClock_ == nullptr biểu thị chế độ thực thi (SystemClock), không cho phép tua giờ.
// - Vô hiệu hóa Copy/Move (= delete) để giữ ổn định các tham chiếu dịch vụ.
class UndoAuditMenu {
public:
    UndoAuditMenu(UndoService& undoService,
                  AuditLog& auditLog,
                  const IClock& clock,
                  SimulatedClock* simulatedClock = nullptr) noexcept;

    UndoAuditMenu(const UndoAuditMenu&) = delete;
    UndoAuditMenu& operator=(const UndoAuditMenu&) = delete;
    UndoAuditMenu(UndoAuditMenu&&) = delete;
    UndoAuditMenu& operator=(UndoAuditMenu&&) = delete;

    // Vòng lặp menu tương tác cho hoàn tác, nhật ký và đồng hồ.
    void run(const std::string& rawRoleCode,
             std::istream& input = std::cin,
             std::ostream& output = std::cout);

    // Hiển thị số lượng thao tác chờ hoàn tác theo vai trò.
    void showUndoStatus(const std::string& rawRoleCode, std::ostream& output) const;

    // Hiển thị danh sách bản ghi AuditLogEntry chỉ đọc.
    void showAuditEntries(const std::vector<AuditLogEntry>& entries, std::ostream& output) const;

    // Hiển thị chế độ đồng hồ hiện hành và mốc thời gian hiện tại.
    void showClockStatus(std::ostream& output) const;

private:
    void handleUndo(const std::string& rawRoleCode, std::istream& input, std::ostream& output);
    void handleClockControl(std::istream& input, std::ostream& output);
    void printUndoResult(const UndoResult& result, std::ostream& output) const;

    UndoService& undoService_;
    AuditLog& auditLog_;
    const IClock& clock_;
    SimulatedClock* simulatedClock_;
};

} // namespace logistics
