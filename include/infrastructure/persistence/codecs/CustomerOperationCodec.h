#pragma once

#include "domain/customer/CustomerOperation.h"

#include <filesystem>
#include <istream>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace logistics {

// Codec lưu/đọc Entity CustomerOperation theo chuẩn UTF-8 pipe-delimited + backslash-escape.
// Schema (4 trường): bookingId|customerId|status|issuedDebitNoteId
// Quy ước lỗi:
// - Sai số trường, trạng thái ngoài tập đóng, lệch cặp (status, issuedDebitNoteId), trùng bookingId
//   hoặc lỗi I/O: ném std::runtime_error.
// - Dữ liệu ID vi phạm bất biến của CustomerOperation: ném std::invalid_argument.
class CustomerOperationCodec {
public:
    static std::string serializeLine(const CustomerOperation& operation);
    static CustomerOperation deserializeLine(std::string_view line);

    static void writeAll(std::ostream& out, const std::vector<const CustomerOperation*>& operations);
    static void writeAll(std::ostream& out, const std::vector<CustomerOperation>& operations);
    static std::vector<CustomerOperation> readAll(std::istream& in);

    static void saveToFile(const std::filesystem::path& filePath,
                           const std::vector<const CustomerOperation*>& operations);
    static void saveToFile(const std::filesystem::path& filePath,
                           const std::vector<CustomerOperation>& operations);
    static std::vector<CustomerOperation> loadFromFile(const std::filesystem::path& filePath);
};

} // namespace logistics
