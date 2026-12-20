#pragma once

#include "domain/booking/Shipment.h"

#include <filesystem>
#include <istream>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace logistics {

// Codec lưu/đọc Entity Shipment (kèm ShipmentStatus, các mốc DateTime, cancellationFee và SurchargeRecord).
// Schema (12 trường):
//   shipmentId|shippingLineId|routeId|containerId|status|createdAt|departedAt|arrivedAt|completedAt|cancelledAt|cancellationFee|surcharges
// Trong đó surcharges rỗng khi không có phụ phí; nếu có thì phân cách ';', mỗi bản ghi gồm 4 trường con phân cách ',':
//   surchargeType,amountInt64,recordedAt,escapedDescription
// Tách delimiter thực hiện trên chuỗi còn nguyên escape ('|' -> ';' -> ','), chỉ unescape ở trường lá.
class ShipmentCodec {
public:
    static std::string serializeLine(const Shipment& shipment);
    static Shipment deserializeLine(std::string_view line);

    static void writeAll(std::ostream& out, const std::vector<const Shipment*>& shipments);
    static void writeAll(std::ostream& out, const std::vector<Shipment>& shipments);
    static std::vector<Shipment> readAll(std::istream& in);

    static void saveToFile(const std::filesystem::path& filePath,
                           const std::vector<const Shipment*>& shipments);
    static void saveToFile(const std::filesystem::path& filePath,
                           const std::vector<Shipment>& shipments);
    static std::vector<Shipment> loadFromFile(const std::filesystem::path& filePath);
};

} // namespace logistics
