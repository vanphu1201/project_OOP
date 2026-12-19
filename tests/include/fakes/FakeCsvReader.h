#pragma once
#include "domain/interfaces/ICsvReader.h"
#include <map>
#include <string>

namespace logistics {
class FakeCsvReader final : public ICsvReader {
public:
    void addFile(std::string path, CsvRows rows);
    CsvRows read(const std::string& path) const override;
private:
    std::map<std::string, CsvRows> files_;
};
}
