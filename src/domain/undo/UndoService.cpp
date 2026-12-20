#include "domain/undo/UndoService.h"

#include <cctype>
#include <exception>
#include <optional>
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

AuditActionKind mapUndoAuditAction(UndoableOperationType opType) noexcept {
    switch (opType) {
        case UndoableOperationType::CreateDraftDebitNote:
            return AuditActionKind::Delete;
        case UndoableOperationType::RecordSurcharge:
        case UndoableOperationType::AllocateContainer:
        case UndoableOperationType::CreateAdjustment:
            return AuditActionKind::Update;
    }
    return AuditActionKind::Update;
}

// Tạo bản chụp before == after (trạng thái hiện tại sau khi đã chốt) phục vụ báo lỗi EC-17.
std::vector<AffectedObjectChange> unchangedSnapshotsAfterCommit(
    const std::vector<AffectedObjectChange>& items) {
    std::vector<AffectedObjectChange> out;
    out.reserve(items.size());
    for (const auto& item : items) {
        out.emplace_back(item.objectType(), item.objectId(), item.afterValue(), item.afterValue());
    }
    return out;
}

// Ghi nhận trường hợp hoàn tác bị từ chối/thất bại và cảnh báo rõ nếu ghi Audit Log lỗi (EC-17).
UndoResult finalizeRejectedUndo(AuditLog& auditLog,
                                const std::string& rawRoleCode,
                                const std::string& correlationId,
                                const UndoResult& rejection) {
    const bool logged = auditLog.recordFailure(
        rawRoleCode,
        rejection.operationType(),
        correlationId,
        rejection.affectedObjects(),
        rejection.rejectionReason()
    );
    if (logged) {
        return rejection;
    }
    return UndoResult::failure(
        rejection.operationType(),
        rejection.affectedObjects(),
        rejection.rejectionReason() + "; failed to append audit log (EC-17)"
    );
}

} // namespace

UndoService::UndoService(IDataRepository& repository, AuditLog& auditLog)
    : repository_(repository), auditLog_(auditLog) {}

std::vector<std::unique_ptr<IUndoableCommand>>& UndoService::stackFor(Role role) noexcept {
    return (role == Role::NVDH) ? nvdhStack_ : nvctStack_;
}

const std::vector<std::unique_ptr<IUndoableCommand>>& UndoService::stackFor(Role role) const noexcept {
    return (role == Role::NVDH) ? nvdhStack_ : nvctStack_;
}

void UndoService::reserveCapacity(Role role) {
    auto& stack = stackFor(role);
    if (stack.capacity() <= stack.size()) {
        stack.reserve(stack.size() + 1);
    }
}

void UndoService::registerCommand(Role role, std::unique_ptr<IUndoableCommand> command) {
    if (!command) {
        throw std::invalid_argument("UndoService cannot register a null command");
    }
    if (command->allowedRole() != role) {
        throw std::invalid_argument("UndoService command allowedRole does not match target role stack");
    }
    stackFor(role).push_back(std::move(command));
}

UndoResult UndoService::undoLast(const std::string& rawRoleCode, const std::string& correlationId) {
    if (isBlank(correlationId)) {
        throw std::invalid_argument("UndoService correlationId must not be blank");
    }

    // EC3: Thiếu hoặc sai mã vai trò -> từ chối an toàn và bảo toàn chuỗi thô trong Audit Log.
    const auto parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        const std::string targetId = isBlank(rawRoleCode) ? "UNKNOWN" : rawRoleCode;
        const UndoResult fail = UndoResult::failure(
            "UNDO_LAST",
            {AffectedObjectChange("UndoStack", targetId, "", "")},
            "Invalid or missing role code"
        );
        return finalizeRejectedUndo(auditLog_, rawRoleCode, correlationId, fail);
    }

    const Role role = *parsedRole;
    const std::string roleText = roleToString(role);
    auto& stack = stackFor(role);

    // EC1: Ngăn xếp hoàn tác của vai trò đang trống -> từ chối an toàn và ghi Audit Log.
    if (stack.empty()) {
        const UndoResult fail = UndoResult::failure(
            "UNDO_LAST",
            {AffectedObjectChange("UndoStack", roleText, "", "")},
            "Undo stack is empty for role"
        );
        return finalizeRejectedUndo(auditLog_, roleText, correlationId, fail);
    }

    const UndoableOperationType opType = stack.back()->operationType();
    bool committed = false;
    std::string committedOpType;
    std::vector<AffectedObjectChange> committedObjects;
    std::optional<UndoResult> rejectedCmdResult;

    try {
        UndoResult cmdResult = [&]() {
            TransactionScope scope(repository_);
            UndoResult result = stack.back()->undo();
            if (!result.succeeded()) {
                // Ra khỏi scope để tự động rollback TRƯỚC khi ghi nhật ký lỗi.
                return result;
            }
            // Lưu thông tin trước khi chốt; chỉ gán committed = true khi scope.commit() không ném lỗi.
            committedOpType = result.operationType();
            committedObjects = result.affectedObjects();
            scope.commit();
            committed = true;
            return result;
        }();

        if (!cmdResult.succeeded()) {
            rejectedCmdResult = std::move(cmdResult);
        } else {
            // Dữ liệu nghiệp vụ đã commit -> gỡ Command khỏi đỉnh stack để không hoàn tác lặp.
            stack.pop_back();

            const bool logged = auditLog_.recordSuccess(
                role,
                committedOpType,
                correlationId,
                mapUndoAuditAction(opType),
                committedObjects
            );
            if (!logged) {
                // EC-17: không báo thành công giả khi ghi Audit Log thất bại sau khi commit.
                return UndoResult::failure(
                    committedOpType,
                    unchangedSnapshotsAfterCommit(committedObjects),
                    "Undo committed in repository but failed to append audit log (EC-17)"
                );
            }
            return cmdResult;
        }
    } catch (const std::exception& ex) {
        if (!committed) {
            // TransactionScope đã tự động rollback; Command vẫn nằm trên đỉnh ngăn xếp.
            const UndoResult fail = UndoResult::failure(
                "UNDO_LAST",
                {AffectedObjectChange("UndoStack", roleText, "", "")},
                std::string("Undo transaction failed and rolled back: ") + ex.what()
            );
            return finalizeRejectedUndo(auditLog_, roleText, correlationId, fail);
        }
        // Trường hợp hiếm: commit thành công nhưng bước ghi nhật ký ném ngoại lệ.
        return UndoResult::failure(
            committedOpType,
            unchangedSnapshotsAfterCommit(committedObjects),
            std::string("Undo committed in repository but audit log threw exception: ") + ex.what()
        );
    }

    // TransactionScope đã rollback xong; ghi nhận từ chối ngoài khối try để không ghi log 2 lần.
    return finalizeRejectedUndo(auditLog_, roleText, correlationId, *rejectedCmdResult);
}

std::size_t UndoService::pendingCount(Role role) const noexcept {
    return stackFor(role).size();
}

bool UndoService::canUndo(Role role) const noexcept {
    return !stackFor(role).empty();
}

} // namespace logistics
