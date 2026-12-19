#include "fakes/FakeAuditLogger.h"

namespace logistics {

namespace {

bool containsObjectId(const AuditLogEntry& entry, const std::string& objectId) noexcept {
    for (const auto& item : entry.affectedObjects()) {
        if (item.objectId() == objectId) {
            return true;
        }
    }
    return false;
}

} // namespace

bool FakeAuditLogger::append(const AuditLogEntry& entry) {
    if (alwaysFailAppend_) {
        return false;
    }
    if (failNextAppend_) {
        failNextAppend_ = false;
        return false;
    }
    entries_.push_back(entry);
    return true;
}

std::vector<AuditLogEntry> FakeAuditLogger::readAll() const {
    return entries_;
}

std::vector<AuditLogEntry> FakeAuditLogger::findByCorrelationId(const std::string& correlationId) const {
    std::vector<AuditLogEntry> matches;
    for (const auto& entry : entries_) {
        if (entry.correlationId() == correlationId) {
            matches.push_back(entry);
        }
    }
    return matches;
}

std::vector<AuditLogEntry> FakeAuditLogger::findByObjectId(const std::string& objectId) const {
    std::vector<AuditLogEntry> matches;
    for (const auto& entry : entries_) {
        if (containsObjectId(entry, objectId)) {
            matches.push_back(entry);
        }
    }
    return matches;
}

void FakeAuditLogger::setFailNextAppend(bool fail) noexcept {
    failNextAppend_ = fail;
}

void FakeAuditLogger::setAlwaysFailAppend(bool fail) noexcept {
    alwaysFailAppend_ = fail;
}

std::size_t FakeAuditLogger::entryCount() const noexcept {
    return entries_.size();
}

} // namespace logistics
