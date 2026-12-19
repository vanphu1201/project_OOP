#pragma once
#include "domain/import/ImportValidator.h"
#include <optional>

namespace logistics {
class ContainerService;
class BookingShipmentService;
class AuditLog;

// Mỗi lần chỉ giữ một bản preview theo giá trị; không sở hữu Service cộng tác.
class ImportService {
public:
    ImportService(const ICsvReader& reader, const ImportValidator& validator,
                  ContainerService& containers, BookingShipmentService& bookings, AuditLog& audit);
    ImportService(const ImportService&) = delete;
    ImportService& operator=(const ImportService&) = delete;
    ImportService(ImportService&&) = delete;
    ImportService& operator=(ImportService&&) = delete;
    ImportReport previewImport(const std::string& roleCode, ImportKind kind, const std::string& path);
    ImportReport confirmImport(const std::string& roleCode, bool confirmed);
private:
    bool record(const std::string& role, const std::string& action,
                const std::string& id, bool result, const std::string& reason) noexcept;
    ImportReport reject(const std::string& role, const std::string& reason);
    const ICsvReader& reader_;
    const ImportValidator& validator_;
    ContainerService& containers_;
    BookingShipmentService& bookings_;
    AuditLog& audit_;
    std::optional<ImportKind> pendingKind_;
    ValidationResult pendingRows_;
};
}
