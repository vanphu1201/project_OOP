#include "infrastructure/persistence/codecs/ShipmentCodec.h"

#include "domain/booking/ShipmentStatus.h"
#include "domain/booking/SurchargeRecord.h"
#include "domain/booking/SurchargeType.h"
#include "domain/common/DateTime.h"
#include "domain/fees/Money.h"
#include "infrastructure/persistence/codecs/BookingCustomerCodecUtils.h"

#include <sstream>
#include <stdexcept>
#include <unordered_set>

namespace logistics {

namespace {

constexpr std::size_t kShipmentFieldCount = 12;
constexpr std::size_t kSurchargeFieldCount = 4;

std::optional<DateTime> parseOptionalDateTime(std::string_view token) {
    if (token.empty()) {
        return std::nullopt;
    }
    return DateTime::parse(token);
}

std::vector<Shipment> deserializeShipmentLines(const std::vector<std::string>& lines) {
    std::vector<Shipment> shipments;
    shipments.reserve(lines.size());
    std::unordered_set<std::string> seenShipmentIds;
    seenShipmentIds.reserve(lines.size());

    for (const std::string& line : lines) {
        Shipment shipment = ShipmentCodec::deserializeLine(line);
        if (!seenShipmentIds.insert(shipment.getShipmentId()).second) {
            throw std::runtime_error(
                "Duplicate shipmentId in Shipment codec data: " + shipment.getShipmentId());
        }
        shipments.push_back(std::move(shipment));
    }
    return shipments;
}

std::string serializeAllShipments(const std::vector<const Shipment*>& shipments) {
    std::ostringstream oss;
    ShipmentCodec::writeAll(oss, shipments);
    return oss.str();
}

} // namespace

std::string ShipmentCodec::serializeLine(const Shipment& shipment) {
    const std::string_view statusText = toString(shipment.getStatus());
    if (statusText.empty()) {
        throw std::runtime_error("ShipmentCodec cannot serialize invalid ShipmentStatus.");
    }

    std::string line;
    line += codec_utils::escapeCodecField(shipment.getShipmentId());
    line += '|';
    line += codec_utils::escapeCodecField(shipment.getShippingLineId());
    line += '|';
    line += codec_utils::escapeCodecField(shipment.getRouteId());
    line += '|';
    if (shipment.getContainerId().has_value()) {
        line += codec_utils::escapeCodecField(*shipment.getContainerId());
    }
    line += '|';
    line += statusText;
    line += '|';
    line += shipment.getCreatedAt().toString();
    line += '|';
    if (shipment.getDepartedAt().has_value()) {
        line += shipment.getDepartedAt()->toString();
    }
    line += '|';
    if (shipment.getArrivedAt().has_value()) {
        line += shipment.getArrivedAt()->toString();
    }
    line += '|';
    if (shipment.getCompletedAt().has_value()) {
        line += shipment.getCompletedAt()->toString();
    }
    line += '|';
    if (shipment.getCancelledAt().has_value()) {
        line += shipment.getCancelledAt()->toString();
    }
    line += '|';
    if (shipment.getCancellationFee().has_value()) {
        line += std::to_string(shipment.getCancellationFee()->getValue());
    }
    line += '|';

    const std::vector<SurchargeRecord>& surcharges = shipment.getSurcharges();
    for (std::size_t i = 0; i < surcharges.size(); ++i) {
        if (i > 0) {
            line += ';';
        }
        const std::string_view surchargeTypeText = toString(surcharges[i].getSurchargeType());
        if (surchargeTypeText.empty()) {
            throw std::runtime_error("ShipmentCodec cannot serialize invalid SurchargeType.");
        }
        line += surchargeTypeText;
        line += ',';
        line += std::to_string(surcharges[i].getAmount().getValue());
        line += ',';
        line += surcharges[i].getRecordedAt().toString();
        line += ',';
        if (surcharges[i].getDescription().has_value()) {
            line += codec_utils::escapeCodecField(*surcharges[i].getDescription());
        }
    }
    return line;
}

Shipment ShipmentCodec::deserializeLine(std::string_view line) {
    line = codec_utils::normalizeCodecLine(line);
    // Tầng 1: tách '|' trên chuỗi còn nguyên escape.
    const std::vector<std::string> fields = codec_utils::splitEscapedCodecFields(line, '|');
    if (fields.size() != kShipmentFieldCount) {
        throw std::runtime_error("Corrupted Shipment codec line: expected 12 fields.");
    }

    const std::string shipmentId = codec_utils::unescapeCodecField(fields[0]);
    const std::string shippingLineId = codec_utils::unescapeCodecField(fields[1]);
    const std::string routeId = codec_utils::unescapeCodecField(fields[2]);

    std::optional<std::string> containerId;
    if (!fields[3].empty()) {
        containerId = codec_utils::unescapeCodecField(fields[3]);
    }

    const std::optional<ShipmentStatus> statusOpt = parseShipmentStatus(fields[4]);
    if (!statusOpt.has_value()) {
        throw std::runtime_error(
            "Corrupted Shipment codec line: invalid ShipmentStatus '" + fields[4] + "'.");
    }

    const DateTime createdAt = DateTime::parse(fields[5]);
    const std::optional<DateTime> departedAt = parseOptionalDateTime(fields[6]);
    const std::optional<DateTime> arrivedAt = parseOptionalDateTime(fields[7]);
    const std::optional<DateTime> completedAt = parseOptionalDateTime(fields[8]);
    const std::optional<DateTime> cancelledAt = parseOptionalDateTime(fields[9]);

    std::optional<Money> cancellationFee;
    if (!fields[10].empty()) {
        cancellationFee = Money(codec_utils::parseStrictInt64(fields[10]));
    }

    std::vector<SurchargeRecord> surcharges;
    if (!fields[11].empty()) {
        // Tầng 2: tách ';' trên chuỗi surcharges còn nguyên escape (KHÔNG unescape trước khi tách).
        const std::vector<std::string> rawRecords =
            codec_utils::splitEscapedCodecFields(fields[11], ';');
        surcharges.reserve(rawRecords.size());

        for (const std::string& rawRecord : rawRecords) {
            // Tầng 3: tách ',' trên từng bản ghi phụ phí còn nguyên escape.
            const std::vector<std::string> parts =
                codec_utils::splitEscapedCodecFields(rawRecord, ',');
            if (parts.size() != kSurchargeFieldCount) {
                throw std::runtime_error(
                    "Corrupted Shipment codec line: SurchargeRecord must have exactly 4 sub-fields.");
            }

            const std::optional<SurchargeType> typeOpt = parseSurchargeType(parts[0]);
            if (!typeOpt.has_value()) {
                throw std::runtime_error(
                    "Corrupted Shipment codec line: invalid SurchargeType '" + parts[0] + "'.");
            }
            const Money amount(codec_utils::parseStrictInt64(parts[1]));
            const DateTime recordedAt = DateTime::parse(parts[2]);

            // Chỉ unescape ở trường lá description.
            std::optional<std::string> description;
            if (!parts[3].empty()) {
                description = codec_utils::unescapeCodecField(parts[3]);
            }

            SurchargeRecord record(*typeOpt, amount, recordedAt, description);
            if (description.has_value() && !record.getDescription().has_value()) {
                throw std::runtime_error(
                    "Corrupted Shipment codec line: SurchargeRecord description is blank.");
            }
            surcharges.push_back(std::move(record));
        }
    }

    Shipment shipment = Shipment::rehydrate(shipmentId,
                                            shippingLineId,
                                            routeId,
                                            containerId,
                                            *statusOpt,
                                            createdAt,
                                            departedAt,
                                            arrivedAt,
                                            completedAt,
                                            cancelledAt,
                                            std::move(surcharges),
                                            cancellationFee);

    if (shipment.getShipmentId() != shipmentId ||
        shipment.getShippingLineId() != shippingLineId ||
        shipment.getRouteId() != routeId ||
        (containerId.has_value() &&
         (!shipment.getContainerId().has_value() || *shipment.getContainerId() != *containerId))) {
        throw std::runtime_error(
            "Corrupted Shipment codec line: identifier has unnormalized whitespace.");
    }

    return shipment;
}

void ShipmentCodec::writeAll(std::ostream& out, const std::vector<const Shipment*>& shipments) {
    std::unordered_set<std::string> seenShipmentIds;
    seenShipmentIds.reserve(shipments.size());

    for (const Shipment* shipment : shipments) {
        if (shipment == nullptr) {
            throw std::invalid_argument(
                "ShipmentCodec::writeAll received a null Shipment pointer.");
        }
        if (!seenShipmentIds.insert(shipment->getShipmentId()).second) {
            throw std::runtime_error(
                "Duplicate shipmentId while writing Shipment codec data: " +
                shipment->getShipmentId());
        }
        out << serializeLine(*shipment) << '\n';
    }
    if (!out.good()) {
        throw std::runtime_error("I/O error while writing Shipment codec stream.");
    }
}

void ShipmentCodec::writeAll(std::ostream& out, const std::vector<Shipment>& shipments) {
    std::vector<const Shipment*> pointers;
    pointers.reserve(shipments.size());
    for (const Shipment& shipment : shipments) {
        pointers.push_back(&shipment);
    }
    writeAll(out, pointers);
}

std::vector<Shipment> ShipmentCodec::readAll(std::istream& in) {
    return deserializeShipmentLines(codec_utils::readNonEmptyCodecLines(in));
}

void ShipmentCodec::saveToFile(const std::filesystem::path& filePath,
                               const std::vector<const Shipment*>& shipments) {
    codec_utils::writeFileAtomically(filePath, serializeAllShipments(shipments));
}

void ShipmentCodec::saveToFile(const std::filesystem::path& filePath,
                               const std::vector<Shipment>& shipments) {
    std::vector<const Shipment*> pointers;
    pointers.reserve(shipments.size());
    for (const Shipment& shipment : shipments) {
        pointers.push_back(&shipment);
    }
    saveToFile(filePath, pointers);
}

std::vector<Shipment> ShipmentCodec::loadFromFile(const std::filesystem::path& filePath) {
    const std::optional<std::vector<std::string>> lines =
        codec_utils::readLinesFromCodecFile(filePath);
    if (!lines.has_value()) {
        return {};
    }
    return deserializeShipmentLines(*lines);
}

} // namespace logistics
