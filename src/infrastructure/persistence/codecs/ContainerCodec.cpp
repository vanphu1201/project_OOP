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
    return codec_utils::escapeField(container.getContainerId()) + "|" +
           codec_utils::escapeField(statusToString(container.getStatus())) + "|" +
           codec_utils::escapeField(container.getShippingRouteId()) + "|" +
           codec_utils::escapeField(container.getShipmentId());
}

Container ContainerCodec::deserializeLine(const std::string& line) {
    std::string cleaned = line;
    if (!cleaned.empty() && cleaned.back() == '\r') {
        cleaned.pop_back();
    }
    const auto fields = codec_utils::splitEscaped(cleaned, '|');
    if (fields.size() != kContainerFieldCount) {
        throw std::invalid_argument("Dong Container phai co dung 4 cot");
    }

    const std::string id = codec_utils::unescapeField(fields[0]);
    const ContainerStatus status = statusFromString(codec_utils::unescapeField(fields[1]));
    const std::string routeId = codec_utils::unescapeField(fields[2]);
    const std::string shipmentId = codec_utils::unescapeField(fields[3]);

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
    codec_utils::writeFileAtomic(filePath, content);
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
    codec_utils::writeFileAtomic(filePath, content);
}

std::vector<Container> ContainerCodec::loadFromFile(const std::filesystem::path& filePath) {
    std::vector<Container> result;
    if (!std::filesystem::exists(filePath)) {
        return result;
    }
    for (const auto& line : codec_utils::readNonEmptyLinesFromFile(filePath)) {
        result.push_back(deserializeLine(line));
    }
    return result;
}

} // namespace logistics