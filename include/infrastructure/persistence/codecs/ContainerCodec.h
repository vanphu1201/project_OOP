#pragma once

#include "domain/transport/Container.h"

#include <filesystem>
#include <istream>
#include <ostream>
#include <string>
#include <vector>

namespace logistics {

// Schema (4 cot, ngan cach bang '|'):
//   containerId|status|shippingRouteId|shipmentId
// status: Available | InUse | OutOfService
class ContainerCodec {
public:
    static std::string serializeLine(const Container& container);
    static Container deserializeLine(const std::string& line);

    static void writeAll(std::ostream& out, const std::vector<Container>& containers);
    static void writeAll(std::ostream& out, const std::vector<const Container*>& containers);
    static std::vector<Container> readAll(std::istream& in);

    static void saveToFile(const std::filesystem::path& filePath,
                           const std::vector<Container>& containers);
    static void saveToFile(const std::filesystem::path& filePath,
                           const std::vector<const Container*>& containers);
    static std::vector<Container> loadFromFile(const std::filesystem::path& filePath);
};

} // namespace logistics