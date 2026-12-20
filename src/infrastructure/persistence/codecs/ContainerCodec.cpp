#include "infrastructure/persistence/codecs/ContainerCodec.h"

#include "infrastructure/persistence/codecs/BookingCustomerCodecUtils.h"

#include <stdexcept>

namespace logistics {

namespace {

constexpr std::size_t kContainerFieldCount = 4;

std::string statusToString(ContainerStatus status) {
    switch (status) {
        case ContainerStatus::Available:
            return "Available";
        case ContainerStatus::InUse:
            return "InUse";
        case ContainerStatus::OutOfService:
            return "OutOfService";
    }
    throw std::invalid_argument("Trang thai Container khong hop le");
}

ContainerStatus statusFromString(const std::string& value) {
    if (value == "Available") {
        return ContainerStatus::Available;
    }
    if (value == "InUse") {
        return ContainerStatus::InUse;
    }
    if (value == "OutOfService") {
        return ContainerStatus::OutOfService;
    }
    throw std::invalid_argument("Khong doc duoc trang thai Container: " + value);
}

} // namespace

std::string ContainerCodec::serializeLine(const Container& container) {
    return codec_utils::escapeCodecField(container.getContainerId()) + "|" +
           codec_utils::escapeCodecField(statusToString(container.getStatus())) + "|" +
           codec_utils::escapeCodecField(container.getShippingRouteId()) + "|" +
           codec_utils::escapeCodecField(container.getShipmentId());
}

Container ContainerCodec::deserializeLine(const std::string& line) {
    const std::string_view cleaned = codec_utils::normalizeCodecLine(line);
    const auto fields = codec_utils::splitEscapedCodecFields(cleaned, '|');
    if (fields.size() != kContainerFieldCount) {
        throw std::invalid_argument("Dong Container phai co dung 4 cot");
    }

    const std::string id = codec_utils::unescapeCodecField(fields[0]);
    const ContainerStatus status = statusFromString(codec_utils::unescapeCodecField(fields[1]));
    const std::string routeId = codec_utils::unescapeCodecField(fields[2]);
    const std::string shipmentId = codec_utils::unescapeCodecField(fields[3]);

    return Container(id, status, routeId, shipmentId);
}

void ContainerCodec::writeAll(std::ostream& out, const std::vector<Container>& containers) {
    for (const auto& container : containers) {
        out << serializeLine(container) << '\n';
    }
    if (!out) {
        throw std::runtime_error("Loi ghi luong du lieu Container");
    }
}

void ContainerCodec::writeAll(std::ostream& out, const std::vector<const Container*>& containers) {
    for (const Container* container : containers) {
        if (container != nullptr) {
            out << serializeLine(*container) << '\n';
        }
    }
    if (!out) {
        throw std::runtime_error("Loi ghi luong du lieu Container");
    }
}

std::vector<Container> ContainerCodec::readAll(std::istream& in) {
    std::vector<Container> result;
    for (const auto& line : codec_utils::readNonEmptyCodecLines(in)) {
        result.push_back(deserializeLine(line));
    }
    return result;
}

void ContainerCodec::saveToFile(const std::filesystem::path& filePath,
                                const std::vector<Container>& containers) {
    std::string content;
    for (const auto& container : containers) {
        content += serializeLine(container);
        content.push_back('\n');
    }
    codec_utils::writeFileAtomically(filePath, content);
}

void ContainerCodec::saveToFile(const std::filesystem::path& filePath,
                                const std::vector<const Container*>& containers) {
    std::string content;
    for (const Container* container : containers) {
        if (container != nullptr) {
            content += serializeLine(*container);
            content.push_back('\n');
        }
    }
    codec_utils::writeFileAtomically(filePath, content);
}

std::vector<Container> ContainerCodec::loadFromFile(const std::filesystem::path& filePath) {
    std::vector<Container> result;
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
