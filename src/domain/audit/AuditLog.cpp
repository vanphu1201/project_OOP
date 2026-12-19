#include "domain/audit/AuditLog.h"

#include <utility>

namespace logistics {

AuditLog::AuditLog(const IClock& clock, IAuditLogger& logger)
    : clock_(clock), logger_(logger) {}

bool AuditLog::recordSuccess(Role role,
                             const std::string& operationType,
                             const std::string& correlationId,
                             AuditActionKind actionKind,
                             std::vector<AffectedObjectChange> affectedObjects) {
    const AuditLogEntry entry(
        roleToString(role),
        clock_.now(),
        operationType,
        correlationId,
        actionKind,
        std::move(affectedObjects),
        true
    );
    return logger_.append(entry);
}

bool AuditLog::recordFailure(const std::string& rawRoleCode,
                             const std::string& operationType,
                             const std::string& correlationId,
                             std::vector<AffectedObjectChange> affectedObjects,
                             const std::string& rejectionReason) {
    const AuditLogEntry entry(
        rawRoleCode,
        clock_.now(),
        operationType,
        correlationId,
        AuditActionKind::Reject,
        std::move(affectedObjects),
        false,
        rejectionReason
    );
    return logger_.append(entry);
}

std::vector<AuditLogEntry> AuditLog::getAllEntries() const {
    return logger_.readAll();
}

std::vector<AuditLogEntry> AuditLog::findByCorrelationId(const std::string& correlationId) const {
    return logger_.findByCorrelationId(correlationId);
}

std::vector<AuditLogEntry> AuditLog::findByObjectId(const std::string& objectId) const {
    return logger_.findByObjectId(objectId);
}

} // namespace logistics
