#include "domain/undo/UndoResult.h"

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

} // namespace

UndoResult::UndoResult(bool succeeded,
                       std::string operationType,
                       std::vector<AffectedObjectChange> affectedObjects,
                       std::string rejectionReason)
    : succeeded_(succeeded),
      operationType_(std::move(operationType)),
      affectedObjects_(std::move(affectedObjects)),
      rejectionReason_(std::move(rejectionReason)) {
    if (isBlank(operationType_)) {
        throw std::invalid_argument("UndoResult operationType must not be blank");
    }
    if (affectedObjects_.empty()) {
        throw std::invalid_argument("UndoResult must contain at least one affected object");
    }
    if (!succeeded_) {
        if (isBlank(rejectionReason_)) {
            throw std::invalid_argument("Failed UndoResult requires a non-blank rejectionReason (C-44)");
        }
        for (const auto& item : affectedObjects_) {
            if (item.beforeValue() != item.afterValue()) {
                throw std::invalid_argument("Failed UndoResult requires unchanged beforeValue and afterValue (C-46)");
            }
        }
    }
}

UndoResult UndoResult::success(std::string operationType,
                               std::vector<AffectedObjectChange> affectedObjects) {
    return UndoResult(true, std::move(operationType), std::move(affectedObjects), "");
}

UndoResult UndoResult::failure(std::string operationType,
                               std::vector<AffectedObjectChange> affectedObjects,
                               std::string rejectionReason) {
    return UndoResult(false, std::move(operationType), std::move(affectedObjects), std::move(rejectionReason));
}

bool UndoResult::succeeded() const noexcept {
    return succeeded_;
}

const std::string& UndoResult::operationType() const noexcept {
    return operationType_;
}

const std::vector<AffectedObjectChange>& UndoResult::affectedObjects() const noexcept {
    return affectedObjects_;
}

const std::string& UndoResult::rejectionReason() const noexcept {
    return rejectionReason_;
}

bool UndoResult::operator==(const UndoResult& other) const noexcept {
    return succeeded_ == other.succeeded_
        && operationType_ == other.operationType_
        && affectedObjects_ == other.affectedObjects_
        && rejectionReason_ == other.rejectionReason_;
}

bool UndoResult::operator!=(const UndoResult& other) const noexcept {
    return !(*this == other);
}

} // namespace logistics
