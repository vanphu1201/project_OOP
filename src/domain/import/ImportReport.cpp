#include "domain/import/ImportReport.h"
#include <stdexcept>
#include <utility>

namespace logistics {
ImportReport::ImportReport(ImportStatus status, std::vector<ImportRowResult> rows, std::string message)
    : status_(status), rows_(std::move(rows)), message_(std::move(message)) {
    switch (status_) {
    case ImportStatus::Preview:
    case ImportStatus::Completed:
    case ImportStatus::Cancelled:
    case ImportStatus::Rejected:
    case ImportStatus::AuditFailed:
        break;
    default:
        throw std::invalid_argument("Trang thai bao cao khong hop le");
    }
    for (const auto& row : rows_) {
        if (row.status != ImportRowStatus::Valid && row.status != ImportRowStatus::Invalid &&
            row.status != ImportRowStatus::Imported)
            throw std::invalid_argument("Trang thai dong khong hop le");
        if ((status_ == ImportStatus::Completed && row.status == ImportRowStatus::Valid) ||
            (row.status == ImportRowStatus::Invalid) != !row.errors.empty() ||
            (row.status == ImportRowStatus::Imported &&
             status_ != ImportStatus::Completed && status_ != ImportStatus::AuditFailed))
            throw std::invalid_argument("Bao cao khong nhat quan");
    }
}
ImportStatus ImportReport::getStatus() const noexcept { return status_; }
ImportCounts ImportReport::getCounts() const noexcept {
    ImportCounts counts;
    counts.totalRows = rows_.size();
    for (const auto& row : rows_) {
        if (row.status == ImportRowStatus::Invalid) ++counts.invalidRows;
        else ++counts.validRows;
        if (row.status == ImportRowStatus::Imported) ++counts.importedRows;
    }
    return counts;
}
std::vector<ImportError> ImportReport::getErrors() const {
    std::vector<ImportError> result;
    for (const auto& row : rows_) result.insert(result.end(), row.errors.begin(), row.errors.end());
    return result;
}
const std::vector<ImportRowResult>& ImportReport::getRows() const & noexcept { return rows_; }
const std::string& ImportReport::getMessage() const & noexcept { return message_; }
std::string ImportReport::getMessage() const && { return message_; }
}
