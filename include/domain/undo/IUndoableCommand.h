#pragma once

#include "domain/common/Role.h"
#include "domain/undo/UndoResult.h"

#include <string>

namespace logistics {

// Bốn thao tác nghiệp vụ duy nhất được phép hoàn tác theo D2 (YCTC5).
enum class UndoableOperationType {
    RecordSurcharge,
    AllocateContainer,
    CreateDraftDebitNote,
    CreateAdjustment
};

// Interface: IUndoableCommand (Domain Core)
// Hợp đồng (P1/P2/P3/P5 — D2 YCTC5, D3 P2/P3):
// - Định nghĩa hợp đồng chung cho đúng 4 thao tác được phép hoàn tác.
// - UndoService giữ quyền sở hữu độc quyền qua std::unique_ptr<IUndoableCommand>
//   và gọi undo() theo nguyên tắc Tell-don't-ask.
// - Destructor ảo bảo đảm hủy đúng Concrete Command qua con trỏ lớp cơ sở.
// - Vô hiệu hóa Copy/Move (= delete) để tránh nhân bản cùng một lệnh hoàn tác.
class IUndoableCommand {
public:
    virtual ~IUndoableCommand() = default;

    IUndoableCommand(const IUndoableCommand&) = delete;
    IUndoableCommand& operator=(const IUndoableCommand&) = delete;
    IUndoableCommand(IUndoableCommand&&) = delete;
    IUndoableCommand& operator=(IUndoableCommand&&) = delete;

    // Vai trò được phép hoàn tác lệnh này (NVDH hoặc NVCT).
    virtual Role allowedRole() const noexcept = 0;

    // Loại thao tác gốc thuộc danh sách 4 thao tác YCTC5.
    virtual UndoableOperationType operationType() const noexcept = 0;

    // Mô tả ngắn gọn phục vụ hiển thị lịch sử/gỡ lỗi.
    virtual std::string description() const = 0;

    // Kiểm tra lại điều kiện nghiệp vụ bằng ID và thực hiện hoàn tác an toàn.
    virtual UndoResult undo() = 0;

protected:
    IUndoableCommand() = default;
};

} // namespace logistics
