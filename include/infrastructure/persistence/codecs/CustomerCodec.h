#pragma once

#include "domain/customer/Customer.h"

#include <filesystem>
#include <istream>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace logistics {

// Codec lưu/đọc Entity Customer theo chuẩn UTF-8 pipe-delimited + backslash-escape.
// Schema (3 trường): customerId|fullName|phoneNumber
// Quy ước lỗi:
// - Sai cấu trúc dòng, sai escape, trùng customerId hoặc lỗi I/O: ném std::runtime_error.
// - Dữ liệu vi phạm bất biến của Customer (SĐT khác 10 chữ số, tên rỗng, ID sai): ném std::invalid_argument.
class CustomerCodec {
public:
    static std::string serializeLine(const Customer& customer);
    static Customer deserializeLine(std::string_view line);

    static void writeAll(std::ostream& out, const std::vector<const Customer*>& customers);
    static void writeAll(std::ostream& out, const std::vector<Customer>& customers);
    static std::vector<Customer> readAll(std::istream& in);

    static void saveToFile(const std::filesystem::path& filePath,
                           const std::vector<const Customer*>& customers);
    static void saveToFile(const std::filesystem::path& filePath,
                           const std::vector<Customer>& customers);
    static std::vector<Customer> loadFromFile(const std::filesystem::path& filePath);
};

} // namespace logistics
