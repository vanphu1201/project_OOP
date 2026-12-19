#include "domain/undo/commands/CreateAdjustmentCommand.h"

#include "domain/documents/DebitNote.h"

#include <cctype>
#include <stdexcept>
#include <utility>

namespace logistics {

namespace {

bool isBlank(const std::string& value) noexcept {
    if (value.empty()) {
        return true;
    }
    for (unsigned char ch : value) {
        if (!std::isspace(ch)) {
            return false;
        }
    }
    return true;
}

std::string snapshotDebitNote(const DebitNote& dn) {
    return "status=" + debitNoteStatusToString(dn.status())
         + ";total=" + std::to_string(dn.calculateAdjustedTotal().getValue())
         + ";adjustments=" + std::to_string(dn.adjustments().size());
}

} // namespace

CreateAdjustmentCommand::CreateAdjustmentCommand(IDataRepository& repository,
                                                 std::string debitNoteId,
                                                 std::string adjustmentId)
    : repository_(repository),
      debitNoteId_(std::move(debitNoteId)),
      adjustmentId_(std::move(adjustmentId)) {
    if (isBlank(debitNoteId_)) {
        throw std::invalid_argument("CreateAdjustmentCommand debitNoteId must not be blank");
    }
    if (isBlank(adjustmentId_)) {
        throw std::invalid_argument("CreateAdjustmentCommand adjustmentId must not be blank");
    }
}

Role CreateAdjustmentCommand::allowedRole() const noexcept {
    return Role::NVCT;
}

UndoableOperationType CreateAdjustmentCommand::operationType() const noexcept {
    return UndoableOperationType::CreateAdjustment;
}

std::string CreateAdjustmentCommand::description() const {
    return "Undo create AdjustmentNote " + adjustmentId_ + " on DebitNote " + debitNoteId_;
}

UndoResult CreateAdjustmentCommand::undo() {
    static const std::string kOpName = "UNDO_CREATE_ADJUSTMENT";

    DebitNote* dn = repository_.findDebitNoteById(debitNoteId_);
    if (dn == nullptr) {
        return UndoResult::failure(
            kOpName,
            {AffectedObjectChange("DebitNote", debitNoteId_, "", "")},
            "DebitNote not found"
        );
    }

    const std::string beforeSnap = snapshotDebitNote(*dn);

    if (!dn->isDraft()) {
        return UndoResult::failure(
            kOpName,
            {AffectedObjectChange("DebitNote", debitNoteId_, beforeSnap, beforeSnap)},
            "Cannot undo adjustment on an issued DebitNote (C-40)"
        );
    }

    if (!dn->hasAdjustment(adjustmentId_)) {
        return UndoResult::failure(
            kOpName,
            {AffectedObjectChange("DebitNote", debitNoteId_, beforeSnap, beforeSnap)},
            "AdjustmentNote not found on DebitNote"
        );
    }

    (void)dn->removeAdjustment(adjustmentId_);
    const std::string afterSnap = snapshotDebitNote(*dn);

    return UndoResult::success(
        kOpName,
        {AffectedObjectChange("DebitNote", debitNoteId_, beforeSnap, afterSnap)}
    );
}

} // namespace logistics
