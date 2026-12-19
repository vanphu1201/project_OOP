#pragma once

#include "domain/interfaces/IDataRepository.h"
#include "domain/undo/IUndoableCommand.h"

#include <string>

namespace logistics {

// Concrete Command: CreateAdjustmentCommand (NVCT — YCTC5)
// Invariants (P1/P2/P3 — D2 YCTC5, C-34, C-36, C-40, C-46, D3):
// - Chỉ giữ tham chiếu không sở hữu IDataRepository& và mã định danh (debitNoteId_, adjustmentId_);
//   tuyệt đối không giữ con trỏ/tham chiếu lâu dài tới DebitNote hay AdjustmentNote.
// - debitNoteId_ và adjustmentId_ không được rỗng hoặc chỉ chứa khoảng trắng.
// - Chỉ hoàn tác khi: DebitNote tồn tại, còn ở trạng thái Draft (chưa phát hành),
//   và chứa phiếu điều chỉnh có mã adjustmentId_.
// - Thực hiện theo Tell-don't-ask qua DebitNote::removeAdjustment(adjustmentId_).
class CreateAdjustmentCommand final : public IUndoableCommand {
public:
    explicit CreateAdjustmentCommand(IDataRepository& repository,
                                     std::string debitNoteId,
                                     std::string adjustmentId);

    Role allowedRole() const noexcept override;
    UndoableOperationType operationType() const noexcept override;
    std::string description() const override;
    UndoResult undo() override;

private:
    IDataRepository& repository_;
    std::string debitNoteId_;
    std::string adjustmentId_;
};

} // namespace logistics
