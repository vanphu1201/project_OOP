#pragma once

#include "domain/transport/ShippingLine.h"

#include <filesystem>
#include <istream>
#include <ostream>
#include <string>
#include <vector>

namespace logistics {

// Schema (3 cot, ngan cach bang '|'):
//   shippingLineId|shippingLineName|routeId1;routeId2;...
class ShippingLineCodec {
public:
    static std::string serializeLine(const ShippingLine& line);
    static ShippingLine deserializeLine(const std::string& line);

    static void writeAll(std::ostream& out, const std::vector<ShippingLine>& lines);
    static void writeAll(std::ostream& out, const std::vector<const ShippingLine*>& lines);
    static std::vector<ShippingLine> readAll(std::istream& in);

    static void saveToFile(const std::filesystem::path& filePath,
                           const std::vector<ShippingLine>& lines);
    static void saveToFile(const std::filesystem::path& filePath,
                           const std::vector<const ShippingLine*>& lines);
    static std::vector<ShippingLine> loadFromFile(const std::filesystem::path& filePath);
};

} // namespace logistics