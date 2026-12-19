#include "domain/audit/AuditLogEntry.h"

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

// --- AffectedObjectChange ---

AffectedObjectChange::AffectedObjectChange(std::string objectType,
                                           std::string objectId,
                                           std::string beforeValue,
                                           std::string afterValue)
    : objectType_(std::move(objectType)),
      objectId_(std::move(objectId)),
      beforeValue_(std::move(beforeValue)),
      afterValue_(std::move(afterValue)) {
    if (isBlank(objectType_)) {
        throw std::invalid_argument("AffectedObjectChange objectType must not be blank");
    }
    if (isBlank(objectId_)) {
        throw std::invalid_argument("AffectedObjectChange objectId must not be blank");
    }
}

const std::string& AffectedObjectChange::objectType() const noexcept {
    return objectType_;
}

const std::string& AffectedObjectChange::objectId() const noexcept {
    return objectId_;
}

const std::string& AffectedObjectChange::beforeValue() const noexcept {
    return beforeValue_;
}

const std::string& AffectedObjectChange::afterValue() const noexcept {
    return afterValue_;
}

bool AffectedObjectChange::operator==(const AffectedObjectChange& other) const noexcept {
    return objectType_ == other.objectType_
        && objectId_ == other.objectId_
        && beforeValue_ == other.beforeValue_
        && afterValue_ == other.afterValue_;
}

bool AffectedObjectChange::operator!=(const AffectedObjectChange& other) const noexcept {
    return !(*this == other);
}

// --- AuditLogEntry ---

AuditLogEntry::AuditLogEntry(std::string roleCode,
                             DateTime timestamp,
                             std::string operationType,
                             std::string correlationId,
                             AuditActionKind actionKind,
                             std::vector<AffectedObjectChange> affectedObjects,
                             bool succeeded,
                             std::string rejectionReason)
    : roleCode_(std::move(roleCode)),
      timestamp_(timestamp),
      operationType_(std::move(operationType)),
      correlationId_(std::move(correlationId)),
      actionKind_(actionKind),
      affectedObjects_(std::move(affectedObjects)),
      succeeded_(succeeded),
      rejectionReason_(std::move(rejectionReason)) {
    if (isBlank(operationType_)) {
        throw std::invalid_argument("AuditLogEntry operationType must not be blank");
    }
    if (isBlank(correlationId_)) {
        throw std::invalid_argument("AuditLogEntry correlationId must not be blank");
    }
    if (affectedObjects_.empty()) {
        throw std::invalid_argument("AuditLogEntry must contain at least one affected object");
    }

    if (succeeded_) {
        if (!isValidRoleCode(roleCode_)) {
            throw std::invalid_argument("Succeeded AuditLogEntry requires a valid role code (NVDH/NVCT)");
        }
        if (!rejectionReason_.empty()) {
            throw std::invalid_argument("Succeeded AuditLogEntry must have an empty rejectionReason");
        }
        if (actionKind_ == AuditActionKind::Reject) {
            throw std::invalid_argument("Succeeded AuditLogEntry cannot use AuditActionKind::Reject");
        }
        if (actionKind_ == AuditActionKind::Create) {
            for (const auto& item : affectedObjects_) {
                if (!item.beforeValue().empty()) {
                    throw std::invalid_argument("Create AuditLogEntry requires empty beforeValue (C-45)");
                }
                if (item.afterValue().empty()) {
                    throw std::invalid_argument("Create AuditLogEntry requires non-empty afterValue (C-45)");
                }
            }
        } else if (actionKind_ == AuditActionKind::Delete) {
            for (const auto& item : affectedObjects_) {
                if (!item.afterValue().empty()) {
                    throw std::invalid_argument("Delete AuditLogEntry requires empty afterValue");
                }
            }
        }
    } else {
        // Khi thất bại: giữ nguyên roleCode_ (kể cả rỗng hoặc sai) để phục vụ truy vết (C-44, EC3 YCTC5).
        if (isBlank(rejectionReason_)) {
            throw std::invalid_argument("Failed AuditLogEntry requires a non-blank rejectionReason (C-44)");
        }
        for (const auto& item : affectedObjects_) {
            if (item.beforeValue() != item.afterValue()) {
                throw std::invalid_argument("Failed AuditLogEntry requires unchanged beforeValue and afterValue (C-46)");
            }
        }
    }
}

const std::string& AuditLogEntry::roleCode() const noexcept {
    return roleCode_;
}

const DateTime& AuditLogEntry::timestamp() const noexcept {
    return timestamp_;
}

const std::string& AuditLogEntry::operationType() const noexcept {
    return operationType_;
}

const std::string& AuditLogEntry::correlationId() const noexcept {
    return correlationId_;
}

AuditActionKind AuditLogEntry::actionKind() const noexcept {
    return actionKind_;
}

const std::vector<AffectedObjectChange>& AuditLogEntry::affectedObjects() const noexcept {
    return affectedObjects_;
}

bool AuditLogEntry::succeeded() const noexcept {
    return succeeded_;
}

const std::string& AuditLogEntry::rejectionReason() const noexcept {
    return rejectionReason_;
}

bool AuditLogEntry::operator==(const AuditLogEntry& other) const noexcept {
    return roleCode_ == other.roleCode_
        && timestamp_ == other.timestamp_
        && operationType_ == other.operationType_
        && correlationId_ == other.correlationId_
        && actionKind_ == other.actionKind_
        && affectedObjects_ == other.affectedObjects_
        && succeeded_ == other.succeeded_
        && rejectionReason_ == other.rejectionReason_;
}

bool AuditLogEntry::operator!=(const AuditLogEntry& other) const noexcept {
    return !(*this == other);
}

} // namespace logistics
