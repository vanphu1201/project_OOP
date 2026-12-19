#pragma once
#include "domain/interfaces/ICsvReader.h"

namespace logistics {
// Tài nguyên tệp được quản lý bằng RAII trong mỗi lần đọc.
class CSVReader final : public ICsvReader {
public:
    CsvRows read(const std::string& path) const override;
};
}
