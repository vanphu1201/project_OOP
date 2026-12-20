#include "infrastructure/persistence/codecs/ShippingRouteCodec.h"

#include "infrastructure/persistence/codecs/BookingCustomerCodecUtils.h"

#include <stdexcept>

namespace logistics {

namespace {

constexpr std::size_t kShippingRouteFieldCount = 4;

std::string joinList(const std::vector<std::string>& items) {
    std::string out;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i > 0) {
            out.push_back(';');
        }
        out += codec_utils::escapeCodecField(items[i]);
    }
    return out;
}

std::vector<std::string> splitList(const std::string& encoded) {
    std::vector<std::string> result;
    if (encoded.empty()) {
        return result;
    }
    for (const auto& item : codec_utils::splitEscapedCodecFields(encoded, ';')) {
        result.push_back(codec_utils::unescapeCodecField(item));
    }
    return result;
}

int parseDistanceKmStrict(const std::string& raw) {
    if (raw.empty()) {
        throw std::invalid_argument("distanceKm trong ShippingRoute khong duoc rong");
    }
    std::size_t pos = 0;
    const int value = std::stoi(raw, &pos);
    if (pos != raw.size() || value <= 0) {
        throw std::invalid_argument("distanceKm trong ShippingRoute khong hop le: " + raw);
    }
    return value;
}

} // namespace

std::string ShippingRouteCodec::serializeLine(const ShippingRoute& route) {
    return codec_utils::escapeCodecField(route.getShippingRouteId()) + "|" +
           codec_utils::escapeCodecField(route.getShippingRouteName()) + "|" +
           std::to_string(route.getDistanceKm()) + "|" +
           joinList(route.getOperatingShippingLineIds());
}

ShippingRoute ShippingRouteCodec::deserializeLine(const std::string& line) {
    const std::string_view cleaned = codec_utils::normalizeCodecLine(line);
    const auto fields = codec_utils::splitEscapedCodecFields(cleaned, '|');
    if (fields.size() != kShippingRouteFieldCount) {
        throw std::invalid_argument("Dong ShippingRoute phai co dung 4 cot");
    }

    const std::string id = codec_utils::unescapeCodecField(fields[0]);
    const std::string name = codec_utils::unescapeCodecField(fields[1]);
    const int distanceKm = parseDistanceKmStrict(codec_utils::unescapeCodecField(fields[2]));
    std::vector<std::string> lines = splitList(fields[3]);

    return ShippingRoute(id, name, distanceKm, std::move(lines));
}

void ShippingRouteCodec::writeAll(std::ostream& out, const std::vector<ShippingRoute>& routes) {
    for (const auto& route : routes) {
        out << serializeLine(route) << '\n';
    }
    if (!out) {
        throw std::runtime_error("Loi ghi luong du lieu ShippingRoute");
    }
}

void ShippingRouteCodec::writeAll(std::ostream& out, const std::vector<const ShippingRoute*>& routes) {
    for (const ShippingRoute* route : routes) {
        if (route != nullptr) {
            out << serializeLine(*route) << '\n';
        }
    }
    if (!out) {
        throw std::runtime_error("Loi ghi luong du lieu ShippingRoute");
    }
}

std::vector<ShippingRoute> ShippingRouteCodec::readAll(std::istream& in) {
    std::vector<ShippingRoute> result;
    for (const auto& line : codec_utils::readNonEmptyCodecLines(in)) {
        result.push_back(deserializeLine(line));
    }
    return result;
}

void ShippingRouteCodec::saveToFile(const std::filesystem::path& filePath,
                                    const std::vector<ShippingRoute>& routes) {
    std::string content;
    for (const auto& route : routes) {
        content += serializeLine(route);
        content.push_back('\n');
    }
    codec_utils::writeFileAtomically(filePath, content);
}

void ShippingRouteCodec::saveToFile(const std::filesystem::path& filePath,
                                    const std::vector<const ShippingRoute*>& routes) {
    std::string content;
    for (const ShippingRoute* route : routes) {
        if (route != nullptr) {
            content += serializeLine(*route);
            content.push_back('\n');
        }
    }
    codec_utils::writeFileAtomically(filePath, content);
}

std::vector<ShippingRoute> ShippingRouteCodec::loadFromFile(const std::filesystem::path& filePath) {
    std::vector<ShippingRoute> result;
    const auto linesOpt = codec_utils::readLinesFromCodecFile(filePath);
    if (!linesOpt.has_value()) {
        return result;
    }
    for (const auto& line : *linesOpt) {
        result.push_back(deserializeLine(line));
    }
    return result;
}

} // namespace logistics
