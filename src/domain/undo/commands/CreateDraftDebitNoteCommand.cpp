#include "domain/undo/commands/CreateDraftDebitNoteCommand.h"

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
         + ";shipmentId=" + dn.shipmentId()
         + ";total=" + std::to_string(dn.calculateAdjustedTotal().getValue())
         + ";adjustments=" + std::to_string(dn.adjustments().size());
}

} // namespace

CreateDraftDebitNoteCommand::CreateDraftDebitNoteCommand(IDataRepository& repository,
                                                         std::string debitNoteId)
    : repository_(repository),
      debitNoteId_(std::move(debitNoteId)) {
    if (isBlank(debitNoteId_)) {
        throw std::invalid_argument("CreateDraftDebitNoteCommand debitNoteId must not be blank");
    }
}

Role CreateDraftDebitNoteCommand::allowedRole() const noexcept {
    return Role::NVCT;
}

UndoableOperationType CreateDraftDebitNoteCommand::operationType() const noexcept {
    return UndoableOperationType::CreateDraftDebitNote;
}

std::string CreateDraftDebitNoteCommand::description() const {
    return "Undo create draft DebitNote " + debitNoteId_;
}

UndoResult CreateDraftDebitNoteCommand::undo() {
    static const std::string kOpName = "UNDO_CREATE_DRAFT_DEBIT_NOTE";

    DebitNote* dn = repository_.findDebitNoteById(debitNoteId_);
    if (dn == nullptr) {
        return UndoResult::failure(
            kOpName,
            {AffectedObjectChange("DebitNote", debitNoteId_, "", "")},
            "DebitNote not found"
        );
    }

    const std::string beforeSnap = snapshotDebitNote(*dn);

    if (!dn->canRevokeDraft()) {
        const std::string reason = dn->isIssued()
            ? "Cannot undo an issued DebitNote (C-40)"
            : "Cannot revoke draft DebitNote while adjustments still exist";
        return UndoResult::failure(
            kOpName,
            {AffectedObjectChange("DebitNote", debitNoteId_, beforeSnap, beforeSnap)},
            reason
        );
    }

    if (!repository_.removeDraftDebitNote(debitNoteId_)) {
        return UndoResult::failure(
            kOpName,
            {AffectedObjectChange("DebitNote", debitNoteId_, beforeSnap, beforeSnap)},
            "Repository failed to remove draft DebitNote"
        );
    }

    // afterValue bắt buộc rỗng để thỏa bất biến AuditActionKind::Delete (D3 P1).
    return UndoResult::success(
        kOpName,
        {AffectedObjectChange("DebitNote", debitNoteId_, beforeSnap, "")}
    );
}

} // namespace logistics
