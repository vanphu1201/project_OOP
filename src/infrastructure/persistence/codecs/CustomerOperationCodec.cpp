#include "infrastructure/persistence/codecs/CustomerOperationCodec.h"

#include "domain/customer/CustomerOperationStatus.h"
#include "infrastructure/persistence/codecs/BookingCustomerCodecUtils.h"

#include <sstream>
#include <stdexcept>
#include <unordered_set>

namespace logistics {

namespace {

constexpr std::size_t kCustomerOperationFieldCount = 4;

std::vector<CustomerOperation> deserializeOperationLines(const std::vector<std::string>& lines) {
    std::vector<CustomerOperation> operations;
    operations.reserve(lines.size());
    std::unordered_set<std::string> seenBookingIds;
    seenBookingIds.reserve(lines.size());

    for (const std::string& line : lines) {
        CustomerOperation op = CustomerOperationCodec::deserializeLine(line);
        if (!seenBookingIds.insert(op.getBookingId()).second) {
            throw std::runtime_error(
                "Duplicate bookingId in CustomerOperation codec data: " + op.getBookingId());
        }
        operations.push_back(std::move(op));
    }
    return operations;
}

std::string serializeAllOperations(const std::vector<const CustomerOperation*>& operations) {
    std::ostringstream oss;
    CustomerOperationCodec::writeAll(oss, operations);
    return oss.str();
}

} // namespace

std::string CustomerOperationCodec::serializeLine(const CustomerOperation& operation) {
    const std::string_view statusText = toString(operation.getStatus());
    if (statusText.empty()) {
        throw std::runtime_error("CustomerOperationCodec cannot serialize invalid status.");
    }

    std::string line;
    line += codec_utils::escapeCodecField(operation.getBookingId());
    line += '|';
    line += codec_utils::escapeCodecField(operation.getCustomerId());
    line += '|';
    line += statusText;
    line += '|';
    if (operation.getIssuedDebitNoteId().has_value()) {
        line += codec_utils::escapeCodecField(*operation.getIssuedDebitNoteId());
    }
    return line;
}

CustomerOperation CustomerOperationCodec::deserializeLine(std::string_view line) {
    line = codec_utils::normalizeCodecLine(line);
    const std::vector<std::string> fields = codec_utils::splitEscapedCodecFields(line, '|');
    if (fields.size() != kCustomerOperationFieldCount) {
        throw std::runtime_error("Corrupted CustomerOperation codec line: expected 4 fields.");
    }

    const std::string bookingId = codec_utils::unescapeCodecField(fields[0]);
    const std::string customerId = codec_utils::unescapeCodecField(fields[1]);
    const std::optional<CustomerOperationStatus> statusOpt =
        parseCustomerOperationStatus(fields[2]);
    if (!statusOpt.has_value()) {
        throw std::runtime_error(
            "Corrupted CustomerOperation codec line: invalid status '" + fields[2] + "'.");
    }
    const std::string rawDebitNoteId = codec_utils::unescapeCodecField(fields[3]);

    CustomerOperation operation(customerId, bookingId);
    if (operation.getBookingId() != bookingId || operation.getCustomerId() != customerId) {
        throw std::runtime_error(
            "Corrupted CustomerOperation codec line: identifier has unnormalized whitespace.");
    }

    switch (*statusOpt) {
        case CustomerOperationStatus::InProgress:
            if (!rawDebitNoteId.empty()) {
                throw std::runtime_error(
                    "Corrupted CustomerOperation codec line: InProgress must not have issuedDebitNoteId.");
            }
            break;

        case CustomerOperationStatus::CancelledPendingDebitNote:
            if (!rawDebitNoteId.empty()) {
                throw std::runtime_error(
                    "Corrupted CustomerOperation codec line: CancelledPendingDebitNote must not have issuedDebitNoteId.");
            }
            operation.markCancelledPendingDebitNote();
            break;

        case CustomerOperationStatus::Completed:
            if (rawDebitNoteId.empty()) {
                throw std::runtime_error(
                    "Corrupted CustomerOperation codec line: Completed requires issuedDebitNoteId.");
            }
            operation.markCompleted(rawDebitNoteId);
            if (!operation.getIssuedDebitNoteId().has_value() ||
                *operation.getIssuedDebitNoteId() != rawDebitNoteId) {
                throw std::runtime_error(
                    "Corrupted CustomerOperation codec line: issuedDebitNoteId has unnormalized whitespace.");
            }
            break;

        case CustomerOperationStatus::Cancelled:
            if (rawDebitNoteId.empty()) {
                throw std::runtime_error(
                    "Corrupted CustomerOperation codec line: Cancelled requires issuedDebitNoteId.");
            }
            operation.markCancelledPendingDebitNote();
            operation.markCancelled(rawDebitNoteId);
            if (!operation.getIssuedDebitNoteId().has_value() ||
                *operation.getIssuedDebitNoteId() != rawDebitNoteId) {
                throw std::runtime_error(
                    "Corrupted CustomerOperation codec line: issuedDebitNoteId has unnormalized whitespace.");
            }
            break;
    }

    return operation;
}

void CustomerOperationCodec::writeAll(std::ostream& out,
                                      const std::vector<const CustomerOperation*>& operations) {
    std::unordered_set<std::string> seenBookingIds;
    seenBookingIds.reserve(operations.size());

    for (const CustomerOperation* operation : operations) {
        if (operation == nullptr) {
            throw std::invalid_argument(
                "CustomerOperationCodec::writeAll received a null CustomerOperation pointer.");
        }
        if (!seenBookingIds.insert(operation->getBookingId()).second) {
            throw std::runtime_error(
                "Duplicate bookingId while writing CustomerOperation codec data: " +
                operation->getBookingId());
        }
        out << serializeLine(*operation) << '\n';
    }
    if (!out.good()) {
        throw std::runtime_error("I/O error while writing CustomerOperation codec stream.");
    }
}

void CustomerOperationCodec::writeAll(std::ostream& out,
                                      const std::vector<CustomerOperation>& operations) {
    std::vector<const CustomerOperation*> pointers;
    pointers.reserve(operations.size());
    for (const CustomerOperation& operation : operations) {
        pointers.push_back(&operation);
    }
    writeAll(out, pointers);
}

std::vector<CustomerOperation> CustomerOperationCodec::readAll(std::istream& in) {
    return deserializeOperationLines(codec_utils::readNonEmptyCodecLines(in));
}

void CustomerOperationCodec::saveToFile(const std::filesystem::path& filePath,
                                        const std::vector<const CustomerOperation*>& operations) {
    codec_utils::writeFileAtomically(filePath, serializeAllOperations(operations));
}

void CustomerOperationCodec::saveToFile(const std::filesystem::path& filePath,
                                        const std::vector<CustomerOperation>& operations) {
    std::vector<const CustomerOperation*> pointers;
    pointers.reserve(operations.size());
    for (const CustomerOperation& operation : operations) {
        pointers.push_back(&operation);
    }
    saveToFile(filePath, pointers);
}

std::vector<CustomerOperation> CustomerOperationCodec::loadFromFile(
    const std::filesystem::path& filePath) {
    const std::optional<std::vector<std::string>> lines =
        codec_utils::readLinesFromCodecFile(filePath);
    if (!lines.has_value()) {
        return {};
    }
    return deserializeOperationLines(*lines);
}

} // namespace logistics
