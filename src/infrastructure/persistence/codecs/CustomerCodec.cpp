#include "infrastructure/persistence/codecs/CustomerCodec.h"

#include "infrastructure/persistence/codecs/BookingCustomerCodecUtils.h"

#include <sstream>
#include <stdexcept>
#include <unordered_set>

namespace logistics {

namespace {

constexpr std::size_t kCustomerFieldCount = 3;

std::vector<Customer> deserializeCustomerLines(const std::vector<std::string>& lines) {
    std::vector<Customer> customers;
    customers.reserve(lines.size());
    std::unordered_set<std::string> seenIds;
    seenIds.reserve(lines.size());

    for (const std::string& line : lines) {
        Customer customer = CustomerCodec::deserializeLine(line);
        if (!seenIds.insert(customer.getCustomerId()).second) {
            throw std::runtime_error(
                "Duplicate customerId in Customer codec data: " + customer.getCustomerId());
        }
        customers.push_back(std::move(customer));
    }
    return customers;
}

std::string serializeAllCustomers(const std::vector<const Customer*>& customers) {
    std::ostringstream oss;
    CustomerCodec::writeAll(oss, customers);
    return oss.str();
}

} // namespace

std::string CustomerCodec::serializeLine(const Customer& customer) {
    std::string line;
    line += codec_utils::escapeCodecField(customer.getCustomerId());
    line += '|';
    line += codec_utils::escapeCodecField(customer.getFullName());
    line += '|';
    line += codec_utils::escapeCodecField(customer.getPhoneNumber());
    return line;
}

Customer CustomerCodec::deserializeLine(std::string_view line) {
    line = codec_utils::normalizeCodecLine(line);
    const std::vector<std::string> fields = codec_utils::splitEscapedCodecFields(line, '|');
    if (fields.size() != kCustomerFieldCount) {
        throw std::runtime_error("Corrupted Customer codec line: expected 3 fields.");
    }

    const std::string customerId = codec_utils::unescapeCodecField(fields[0]);
    const std::string fullName = codec_utils::unescapeCodecField(fields[1]);
    const std::string phoneNumber = codec_utils::unescapeCodecField(fields[2]);

    Customer customer(customerId, fullName, phoneNumber);
    if (customer.getCustomerId() != customerId) {
        throw std::runtime_error(
            "Corrupted Customer codec line: customerId has unnormalized whitespace.");
    }
    return customer;
}

void CustomerCodec::writeAll(std::ostream& out, const std::vector<const Customer*>& customers) {
    std::unordered_set<std::string> seenIds;
    seenIds.reserve(customers.size());

    for (const Customer* customer : customers) {
        if (customer == nullptr) {
            throw std::invalid_argument("CustomerCodec::writeAll received a null Customer pointer.");
        }
        if (!seenIds.insert(customer->getCustomerId()).second) {
            throw std::runtime_error(
                "Duplicate customerId while writing Customer codec data: " +
                customer->getCustomerId());
        }
        out << serializeLine(*customer) << '\n';
    }
    if (!out.good()) {
        throw std::runtime_error("I/O error while writing Customer codec stream.");
    }
}

void CustomerCodec::writeAll(std::ostream& out, const std::vector<Customer>& customers) {
    std::vector<const Customer*> pointers;
    pointers.reserve(customers.size());
    for (const Customer& customer : customers) {
        pointers.push_back(&customer);
    }
    writeAll(out, pointers);
}

std::vector<Customer> CustomerCodec::readAll(std::istream& in) {
    return deserializeCustomerLines(codec_utils::readNonEmptyCodecLines(in));
}

void CustomerCodec::saveToFile(const std::filesystem::path& filePath,
                               const std::vector<const Customer*>& customers) {
    codec_utils::writeFileAtomically(filePath, serializeAllCustomers(customers));
}

void CustomerCodec::saveToFile(const std::filesystem::path& filePath,
                               const std::vector<Customer>& customers) {
    std::vector<const Customer*> pointers;
    pointers.reserve(customers.size());
    for (const Customer& customer : customers) {
        pointers.push_back(&customer);
    }
    saveToFile(filePath, pointers);
}

std::vector<Customer> CustomerCodec::loadFromFile(const std::filesystem::path& filePath) {
    const std::optional<std::vector<std::string>> lines =
        codec_utils::readLinesFromCodecFile(filePath);
    if (!lines.has_value()) {
        return {};
    }
    return deserializeCustomerLines(*lines);
}

} // namespace logistics
