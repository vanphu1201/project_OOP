#pragma once
#include "domain/import/ImportValidator.h"
#include <utility>

namespace logistics {
class ImportService;

// Giữ kết quả của một lượt kiểm tra; chỉ được xác nhận hoặc hủy một lần.
class ImportPreview {
public:
    ImportPreview(const ImportPreview&) = delete;
    ImportPreview& operator=(const ImportPreview&) = delete;
    ImportPreview(ImportPreview&&) = delete;
    ImportPreview& operator=(ImportPreview&&) = delete;

    ImportKind getKind() const noexcept { return kind_; }
    std::string getCorrelationId() const { return correlationId_; }
    const ImportReport& getReport() const & noexcept { return report_; }
    const ImportReport& getReport() const && = delete;

private:
    friend class ImportService;

    ImportPreview(ImportKind kind, ImportReport report, std::string correlationId)
        : kind_(kind), report_(std::move(report)), correlationId_(std::move(correlationId)) {}

    ImportKind kind_;
    ImportReport report_;
    std::string correlationId_;
    bool consumed_ = false;
};
}
