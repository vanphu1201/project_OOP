#pragma once
#include "domain/interfaces/ICsvReader.h"
#include <string>
#include <vector>

namespace logistics {
enum class ImportStatus { Preview, Completed, Cancelled, Rejected, AuditFailed };
enum class ImportRowStatus { Valid, Invalid, Imported };
struct ImportError {
    std::size_t line;
    std::string field, objectId, reason;
};
struct ImportRowResult {
    CsvRow row;
    std::string objectId;
    ImportRowStatus status;
    std::vector<ImportError> errors;
};
struct ImportCounts {
    std::size_t totalRows = 0, validRows = 0, invalidRows = 0, importedRows = 0;
};

// Số liệu được tính từ danh sách kết quả, không giữ con trỏ tới dữ liệu tạm.
class ImportReport {
public:
    ImportReport(ImportStatus status, std::vector<ImportRowResult> rows, std::string message);
    ImportStatus getStatus() const noexcept;
    ImportCounts getCounts() const noexcept;
    std::vector<ImportError> getErrors() const;
    const std::vector<ImportRowResult>& getRows() const & noexcept;
    const std::vector<ImportRowResult>& getRows() const && = delete;
    const std::string& getMessage() const & noexcept;
    std::string getMessage() const &&;
private:
    ImportStatus status_;
    std::vector<ImportRowResult> rows_;
    std::string message_;
};
}
