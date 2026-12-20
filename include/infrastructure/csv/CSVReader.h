#pragma once
#include "domain/interfaces/ICsvReader.h"

namespace logistics {
// Tài nguyên tệp được quản lý bằng RAII trong mỗi lần đọc.
class CSVReader final : public ICsvReader {
public:
    static constexpr std::size_t kMaxFileBytes = 16U * 1024U * 1024U;
    static constexpr std::size_t kMaxRows = 100000;
    static constexpr std::size_t kMaxFieldBytes = 64U * 1024U;
    static constexpr std::size_t kMaxFieldsPerRow = 128;
    CsvRows read(const std::string& path) const override;
};
}
