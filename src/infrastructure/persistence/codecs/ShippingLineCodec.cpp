#include "infrastructure/persistence/codecs/ShippingLineCodec.h"

#include "infrastructure/persistence/codecs/BookingCustomerCodecUtils.h"

#include <stdexcept>

namespace logistics {

namespace {

constexpr std::size_t kShippingLineFieldCount = 3;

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

} // namespace

std::string ShippingLineCodec::serializeLine(const ShippingLine& line) {
    return codec_utils::escapeCodecField(line.getShippingLineId()) + "|" +
           codec_utils::escapeCodecField(line.getShippingLineName()) + "|" +
           joinList(line.getOperatingShippingRouteIds());
}

ShippingLine ShippingLineCodec::deserializeLine(const std::string& line) {
    const std::string_view cleaned = codec_utils::normalizeCodecLine(line);
    const auto fields = codec_utils::splitEscapedCodecFields(cleaned, '|');
    if (fields.size() != kShippingLineFieldCount) {
        throw std::invalid_argument("Dong ShippingLine phai co dung 3 cot");
    }

    const std::string id = codec_utils::unescapeCodecField(fields[0]);
    const std::string name = codec_utils::unescapeCodecField(fields[1]);
    std::vector<std::string> routes = splitList(fields[2]);

    return ShippingLine(id, name, std::move(routes));
}

void ShippingLineCodec::writeAll(std::ostream& out, const std::vector<ShippingLine>& lines) {
    for (const auto& item : lines) {
        out << serializeLine(item) << '\n';
    }
    if (!out) {
        throw std::runtime_error("Loi ghi luong du lieu ShippingLine");
    }
}

void ShippingLineCodec::writeAll(std::ostream& out, const std::vector<const ShippingLine*>& lines) {
    for (const ShippingLine* item : lines) {
        if (item != nullptr) {
            out << serializeLine(*item) << '\n';
        }
    }
    if (!out) {
        throw std::runtime_error("Loi ghi luong du lieu ShippingLine");
    }
}

std::vector<ShippingLine> ShippingLineCodec::readAll(std::istream& in) {
    std::vector<ShippingLine> result;
    for (const auto& line : codec_utils::readNonEmptyCodecLines(in)) {
        result.push_back(deserializeLine(line));
    }
    return result;
}

void ShippingLineCodec::saveToFile(const std::filesystem::path& filePath,
                                   const std::vector<ShippingLine>& lines) {
    std::string content;
    for (const auto& item : lines) {
        content += serializeLine(item);
        content.push_back('\n');
    }
    codec_utils::writeFileAtomically(filePath, content);
}

void ShippingLineCodec::saveToFile(const std::filesystem::path& filePath,
                                   const std::vector<const ShippingLine*>& lines) {
    std::string content;
    for (const ShippingLine* item : lines) {
        if (item != nullptr) {
            content += serializeLine(*item);
            content.push_back('\n');
        }
    }
    codec_utils::writeFileAtomically(filePath, content);
}

std::vector<ShippingLine> ShippingLineCodec::loadFromFile(const std::filesystem::path& filePath) {
    std::vector<ShippingLine> result;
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
