#pragma once
#include "domain/import/ImportPreview.h"

namespace logistics {
class ContainerService;
class BookingShipmentService;
class AuditLog;

// Điều phối nhập dữ liệu; không giữ trạng thái của lượt preview.
class ImportService {
public:
    ImportService(const ICsvReader& reader, const ImportValidator& validator,
                  ContainerService& containers, BookingShipmentService& bookings, AuditLog& audit);
    ImportService(const ImportService&) = delete;
    ImportService& operator=(const ImportService&) = delete;
    ImportService(ImportService&&) = delete;
    ImportService& operator=(ImportService&&) = delete;
    ImportPreview previewImport(const std::string& roleCode, ImportKind kind, const std::string& path);
    ImportReport confirmImport(const std::string& roleCode, ImportPreview& preview, bool confirmed);
private:
    bool record(const std::string& role, const std::string& action,
                const std::string& id, bool result, const std::string& reason,
                const std::string& correlationId) noexcept;
    ImportReport reject(const std::string& role, const std::string& reason,
                        const std::string& correlationId);
    std::string nextCorrelationId() const;
    const ICsvReader& reader_;
    const ImportValidator& validator_;
    ContainerService& containers_;
    BookingShipmentService& bookings_;
    AuditLog& audit_;
};
}
