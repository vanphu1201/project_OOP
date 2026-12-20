#pragma once
#include <cstddef>
#include <string>
#include <vector>

namespace logistics {
struct CsvRow {
    std::size_t line;
    std::vector<std::string> fields;
};
using CsvRows = std::vector<CsvRow>;
class ICsvReader {
public:
    virtual ~ICsvReader() = default;
    ICsvReader(const ICsvReader&) = delete;
    ICsvReader& operator=(const ICsvReader&) = delete;
    ICsvReader(ICsvReader&&) = delete;
    ICsvReader& operator=(ICsvReader&&) = delete;
    virtual CsvRows read(const std::string& path) const = 0;
protected:
    ICsvReader() = default;
};
}
