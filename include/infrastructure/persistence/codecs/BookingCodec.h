#pragma once

#include "domain/booking/Booking.h"

#include <filesystem>
#include <istream>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace logistics {

// Codec lưu/đọc Entity Booking (kèm BookingStatus và danh sách CargoItem).
// Schema (8 trường):
//   bookingId|customerId|shippingLineId|routeId|bookingDate|cutOffTime|status|cargoItems
// Trong đó cargoItems phân cách ';', mỗi dòng hàng gồm 2 trường con phân cách ',':
//   escapedProductName,amountInt64
// Tách delimiter thực hiện trên chuỗi còn nguyên escape ('|' -> ';' -> ','), chỉ unescape ở trường lá.
class BookingCodec {
public:
    static std::string serializeLine(const Booking& booking);
    static Booking deserializeLine(std::string_view line);

    static void writeAll(std::ostream& out, const std::vector<const Booking*>& bookings);
    static void writeAll(std::ostream& out, const std::vector<Booking>& bookings);
    static std::vector<Booking> readAll(std::istream& in);

    static void saveToFile(const std::filesystem::path& filePath,
                           const std::vector<const Booking*>& bookings);
    static void saveToFile(const std::filesystem::path& filePath,
                           const std::vector<Booking>& bookings);
    static std::vector<Booking> loadFromFile(const std::filesystem::path& filePath);
};

} // namespace logistics
