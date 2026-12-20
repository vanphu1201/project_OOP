#pragma once

#include "domain/transport/ShippingRoute.h"

#include <filesystem>
#include <istream>
#include <ostream>
#include <string>
#include <vector>

namespace logistics {

// Schema (4 cot, ngan cach bang '|'):
//   shippingRouteId|shippingRouteName|distanceKm|lineId1;lineId2;...
class ShippingRouteCodec {
public:
    static std::string serializeLine(const ShippingRoute& route);
    static ShippingRoute deserializeLine(const std::string& line);

    static void writeAll(std::ostream& out, const std::vector<ShippingRoute>& routes);
    static void writeAll(std::ostream& out, const std::vector<const ShippingRoute*>& routes);
    static std::vector<ShippingRoute> readAll(std::istream& in);

    static void saveToFile(const std::filesystem::path& filePath,
                           const std::vector<ShippingRoute>& routes);
    static void saveToFile(const std::filesystem::path& filePath,
                           const std::vector<const ShippingRoute*>& routes);
    static std::vector<ShippingRoute> loadFromFile(const std::filesystem::path& filePath);
};

} // namespace logistics