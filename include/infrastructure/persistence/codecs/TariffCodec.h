#pragma once

#include "domain/fees/Tariff.h"
#include <filesystem>
#include <istream>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace logistics {

// Định dạng pipe-delimited UTF-8, không ghi BOM, dùng helper codec chung.
class TariffCodec {
public:
    static std::string serializeLine(const Tariff& tariff);
    static Tariff deserializeLine(std::string_view line);
    static void writeAll(std::ostream& out, const std::vector<const Tariff*>& tariffs);
    static void writeAll(std::ostream& out, const std::vector<Tariff>& tariffs);
    static std::vector<Tariff> readAll(std::istream& in);
    static void saveToFile(const std::filesystem::path& filePath,
                           const std::vector<const Tariff*>& tariffs);
    static void saveToFile(const std::filesystem::path& filePath,
                           const std::vector<Tariff>& tariffs);
    static std::vector<Tariff> loadFromFile(const std::filesystem::path& filePath);
};

}
