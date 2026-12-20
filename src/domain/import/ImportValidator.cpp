#include "domain/import/ImportValidator.h"
#include "domain/interfaces/IDataRepository.h"
#include "domain/interfaces/IClock.h"
#include "domain/transport/ShippingRoute.h"
#include "domain/transport/ShippingLine.h"
#include <charconv>
#include <map>
#include <stdexcept>
#include <cstdint>
#include <utility>
#include <system_error>

namespace logistics {
namespace {
const std::vector<std::string> containerHeader{"containerId", "status"};
const std::vector<std::string> bookingHeader{
    "requestId", "customerId", "shippingLineId", "routeId", "cutOffTime", "cargoItems"
};
bool blank(const std::string& text) {
    return text.find_first_not_of(" \t\r\n") == std::string::npos;
}
bool validId(const std::string& text) {
    return !text.empty() && text.find_first_not_of(
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") == std::string::npos;
}
std::int64_t parseInteger(const std::string& text) {
    std::int64_t result = 0;
    auto converted = std::from_chars(text.data(), text.data() + text.size(), result);
    if (converted.ec != std::errc{} || converted.ptr != text.data() + text.size())
        throw std::invalid_argument("Can so nguyen hop le");
    return result;
}
DateTime parseDate(const std::string& text) {
    if (text.size() != 19)
        throw std::invalid_argument("Can YYYY-MM-DD HH:MM:SS");
    return DateTime::parse(text);
}
std::vector<CargoItem> parseCargo(const std::string& text) {
    std::vector<CargoItem> items;
    std::size_t start = 0;
    Money total(0);
    do {
        const auto end = text.find(';', start);
        const auto item = text.substr(start, end == std::string::npos ? end : end - start);
        const auto separator = item.find('|');
        if (separator == std::string::npos || item.find('|', separator + 1) != std::string::npos ||
            blank(item.substr(0, separator)))
            throw std::invalid_argument("Hang hoa can ten|thanhTien");
        const Money amount(parseInteger(item.substr(separator + 1)));
        if (amount <= Money(0)) throw std::invalid_argument("Thanh tien phai duong");
        items.emplace_back(item.substr(0, separator), amount);
        total = total + amount;
        if (end == std::string::npos) break;
        start = end + 1;
    } while (start <= text.size());
    return items;
}
}
ImportValidator::ImportValidator(const IDataRepository& repository, const IClock& clock)
    : repository_(repository), clock_(clock) {}

BookingImportRequest ImportValidator::parseBooking(const CsvRow& row) {
    if (row.fields.size() != bookingHeader.size()) throw std::invalid_argument("Sai so cot Booking");
    return {row.fields[0], row.fields[1], row.fields[2], row.fields[3],
            parseDate(row.fields[4]), parseCargo(row.fields[5])};
}
ImportRowResult ImportValidator::validateRow(const CsvRow& row, ImportKind kind) const {
    if (kind != ImportKind::Container && kind != ImportKind::Booking)
        throw std::invalid_argument("Loai nhap khong hop le");
    ImportRowResult result{row, row.fields.empty() ? "" : row.fields[0], ImportRowStatus::Valid, {}};
    auto error = [&](std::string field, std::string reason) {
        result.status = ImportRowStatus::Invalid;
        result.errors.push_back({row.line, std::move(field), result.objectId, std::move(reason)});
    };
    const auto& header = kind == ImportKind::Container ? containerHeader : bookingHeader;
    if (row.fields.size() != header.size()) {
        error("CSV", "Sai so cot");
        return result;
    }
    if (!validId(row.fields[0])) error(header[0], "Ma thieu hoac sai dinh dang");
    if (kind == ImportKind::Container) {
        if (repository_.findContainerById(row.fields[0])) error("containerId", "Ma da ton tai");
        if (row.fields[1] != "Available" && row.fields[1] != "OutOfService")
            error("status", "Khong duoc nhap Container dang khai thac hoac trang thai sai");
    } else {
        for (std::size_t i = 1; i <= 3; ++i)
            if (!validId(row.fields[i])) error(header[i], "Ma thieu hoac sai dinh dang");
        if (!repository_.findCustomerById(row.fields[1])) error("customerId", "Khach hang khong ton tai");
        const auto line = repository_.findShippingLineById(row.fields[2]);
        const auto route = repository_.findShippingRouteById(row.fields[3]);
        if (!line) error("shippingLineId", "Hang tau khong ton tai");
        if (!route) error("routeId", "Tuyen khong ton tai");
        else {
            if (!route->isOperatedBy(row.fields[2]) ||
                (line && !line->operatesShippingRoute(row.fields[3])))
                error("shippingLineId", "Hang tau khong khai thac tuyen");
        }
        try {
            if (parseDate(row.fields[4]) <= clock_.now())
                error("cutOffTime", "Cat mang phai sau thoi diem cap Booking");
        } catch (const std::invalid_argument& ex) { error("cutOffTime", ex.what()); }
        try { (void)parseCargo(row.fields[5]); }
        catch (const std::exception& ex) { error("cargoItems", ex.what()); }
    }
    return result;
}
ValidationResult ImportValidator::validate(const CsvRows& rows, ImportKind kind) const {
    if (kind != ImportKind::Container && kind != ImportKind::Booking)
        throw std::invalid_argument("Loai nhap khong hop le");
    const auto& header = kind == ImportKind::Container ? containerHeader : bookingHeader;
    if (rows.size() < 2 || rows.front().fields != header)
        throw std::invalid_argument("CSV rong hoac sai tieu de");
    std::map<std::string, std::size_t> frequency;
    for (std::size_t i = 1; i < rows.size(); ++i)
        if (!rows[i].fields.empty()) ++frequency[rows[i].fields.front()];
    ValidationResult result;
    for (std::size_t i = 1; i < rows.size(); ++i) {
        auto item = validateRow(rows[i], kind);
        if (!item.objectId.empty() && frequency[item.objectId] > 1) {
            item.status = ImportRowStatus::Invalid;
            item.errors.push_back({item.row.line, header[0], item.objectId, "Ma trung trong tap tin"});
        }
        result.push_back(std::move(item));
    }
    return result;
}
}
