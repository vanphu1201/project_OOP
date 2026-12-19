#pragma once

#include "domain/interfaces/IDataRepository.h"
#include "domain/undo/IUndoableCommand.h"

#include <string>

namespace logistics {

// Concrete Command: CreateDraftDebitNoteCommand (NVCT — YCTC5)
// Invariants (P1/P2/P3 — D2 YCTC5, C-31, C-34, C-40, C-46, D3):
// - Chỉ giữ tham chiếu không sở hữu IDataRepository& và mã định danh debitNoteId_;
//   tuyệt đối không giữ con trỏ/tham chiếu lâu dài tới DebitNote.
// - debitNoteId_ không được rỗng hoặc chỉ chứa khoảng trắng.
// - Chỉ hoàn tác khi: DebitNote tồn tại và canRevokeDraft() == true (chưa phát hành
//   và không còn phiếu điều chỉnh phụ thuộc).
// - Khi thành công, trả về afterValue == "" đúng bất biến AuditActionKind::Delete (D3 P1).
class CreateDraftDebitNoteCommand final : public IUndoableCommand {
public:
    explicit CreateDraftDebitNoteCommand(IDataRepository& repository,
                                         std::string debitNoteId);

    Role allowedRole() const noexcept override;
    UndoableOperationType operationType() const noexcept override;
    std::string description() const override;
    UndoResult undo() override;

private:
    IDataRepository& repository_;
    std::string debitNoteId_;
};

} // namespace logistics
