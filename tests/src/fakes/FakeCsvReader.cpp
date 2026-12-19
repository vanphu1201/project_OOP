#include "fakes/FakeCsvReader.h"
#include <stdexcept>
#include <utility>

namespace logistics {
void FakeCsvReader::addFile(std::string path, CsvRows rows) {
    files_.insert_or_assign(std::move(path), std::move(rows));
}
CsvRows FakeCsvReader::read(const std::string& path) const {
    const auto it = files_.find(path);
    if (it == files_.end()) throw std::runtime_error("Fake: khong co file");
    return it->second;
}
}
