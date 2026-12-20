#include "infrastructure/persistence/codecs/BookingCodec.h"

#include "domain/booking/BookingStatus.h"
#include "domain/booking/CargoItem.h"
#include "domain/common/DateTime.h"
#include "domain/fees/Money.h"
#include "infrastructure/persistence/codecs/BookingCustomerCodecUtils.h"

#include <sstream>
#include <stdexcept>
#include <unordered_set>

namespace logistics {

namespace {

constexpr std::size_t kBookingFieldCount = 8;
constexpr std::size_t kCargoItemFieldCount = 2;

std::vector<Booking> deserializeBookingLines(const std::vector<std::string>& lines) {
    std::vector<Booking> bookings;
    bookings.reserve(lines.size());
    std::unordered_set<std::string> seenBookingIds;
    seenBookingIds.reserve(lines.size());

    for (const std::string& line : lines) {
        Booking booking = BookingCodec::deserializeLine(line);
        if (!seenBookingIds.insert(booking.getBookingId()).second) {
            throw std::runtime_error(
                "Duplicate bookingId in Booking codec data: " + booking.getBookingId());
        }
        bookings.push_back(std::move(booking));
    }
    return bookings;
}

std::string serializeAllBookings(const std::vector<const Booking*>& bookings) {
    std::ostringstream oss;
    BookingCodec::writeAll(oss, bookings);
    return oss.str();
}

} // namespace

std::string BookingCodec::serializeLine(const Booking& booking) {
    const std::string_view statusText = toString(booking.getStatus());
    if (statusText.empty()) {
        throw std::runtime_error("BookingCodec cannot serialize invalid BookingStatus.");
    }

    std::string line;
    line += codec_utils::escapeCodecField(booking.getBookingId());
    line += '|';
    line += codec_utils::escapeCodecField(booking.getCustomerId());
    line += '|';
    line += codec_utils::escapeCodecField(booking.getShippingLineId());
    line += '|';
    line += codec_utils::escapeCodecField(booking.getRouteId());
    line += '|';
    line += booking.getBookingDate().toString();
    line += '|';
    line += booking.getCutOffTime().toString();
    line += '|';
    line += statusText;
    line += '|';

    const std::vector<CargoItem>& items = booking.getCargoItems();
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i > 0) {
            line += ';';
        }
        line += codec_utils::escapeCodecField(items[i].getProductName());
        line += ',';
        line += std::to_string(items[i].getAmount().getValue());
    }
    return line;
}

Booking BookingCodec::deserializeLine(std::string_view line) {
    line = codec_utils::normalizeCodecLine(line);
    // Tầng 1: tách '|' trên chuỗi còn nguyên escape.
    const std::vector<std::string> fields = codec_utils::splitEscapedCodecFields(line, '|');
    if (fields.size() != kBookingFieldCount) {
        throw std::runtime_error("Corrupted Booking codec line: expected 8 fields.");
    }

    const std::string bookingId = codec_utils::unescapeCodecField(fields[0]);
    const std::string customerId = codec_utils::unescapeCodecField(fields[1]);
    const std::string shippingLineId = codec_utils::unescapeCodecField(fields[2]);
    const std::string routeId = codec_utils::unescapeCodecField(fields[3]);
    const DateTime bookingDate = DateTime::parse(fields[4]);
    const DateTime cutOffTime = DateTime::parse(fields[5]);

    const std::optional<BookingStatus> statusOpt = parseBookingStatus(fields[6]);
    if (!statusOpt.has_value()) {
        throw std::runtime_error(
            "Corrupted Booking codec line: invalid BookingStatus '" + fields[6] + "'.");
    }

    if (fields[7].empty()) {
        throw std::runtime_error("Corrupted Booking codec line: cargoItems must not be empty.");
    }

    // Tầng 2: tách ';' trên chuỗi cargoItems còn nguyên escape (KHÔNG unescape trước khi tách).
    const std::vector<std::string> rawItems =
        codec_utils::splitEscapedCodecFields(fields[7], ';');
    std::vector<CargoItem> cargoItems;
    cargoItems.reserve(rawItems.size());

    for (const std::string& rawItem : rawItems) {
        // Tầng 3: tách ',' trên từng mục hàng còn nguyên escape.
        const std::vector<std::string> parts = codec_utils::splitEscapedCodecFields(rawItem, ',');
        if (parts.size() != kCargoItemFieldCount) {
            throw std::runtime_error(
                "Corrupted Booking codec line: CargoItem must have exactly 2 sub-fields.");
        }

        // Chỉ unescape ở trường lá productName.
        const std::string productName = codec_utils::unescapeCodecField(parts[0]);
        const std::int64_t amountValue = codec_utils::parseStrictInt64(parts[1]);
        cargoItems.emplace_back(productName, Money(amountValue));
    }

    Booking booking(bookingId,
                    customerId,
                    shippingLineId,
                    routeId,
                    bookingDate,
                    cutOffTime,
                    std::move(cargoItems));

    if (booking.getBookingId() != bookingId ||
        booking.getCustomerId() != customerId ||
        booking.getShippingLineId() != shippingLineId ||
        booking.getRouteId() != routeId) {
        throw std::runtime_error(
            "Corrupted Booking codec line: identifier has unnormalized whitespace.");
    }

    if (*statusOpt == BookingStatus::Cancelled) {
        booking.cancel();
    }

    return booking;
}

void BookingCodec::writeAll(std::ostream& out, const std::vector<const Booking*>& bookings) {
    std::unordered_set<std::string> seenBookingIds;
    seenBookingIds.reserve(bookings.size());

    for (const Booking* booking : bookings) {
        if (booking == nullptr) {
            throw std::invalid_argument("BookingCodec::writeAll received a null Booking pointer.");
        }
        if (!seenBookingIds.insert(booking->getBookingId()).second) {
            throw std::runtime_error(
                "Duplicate bookingId while writing Booking codec data: " +
                booking->getBookingId());
        }
        out << serializeLine(*booking) << '\n';
    }
    if (!out.good()) {
        throw std::runtime_error("I/O error while writing Booking codec stream.");
    }
}

void BookingCodec::writeAll(std::ostream& out, const std::vector<Booking>& bookings) {
    std::vector<const Booking*> pointers;
    pointers.reserve(bookings.size());
    for (const Booking& booking : bookings) {
        pointers.push_back(&booking);
    }
    writeAll(out, pointers);
}

std::vector<Booking> BookingCodec::readAll(std::istream& in) {
    return deserializeBookingLines(codec_utils::readNonEmptyCodecLines(in));
}

void BookingCodec::saveToFile(const std::filesystem::path& filePath,
                              const std::vector<const Booking*>& bookings) {
    codec_utils::writeFileAtomically(filePath, serializeAllBookings(bookings));
}

void BookingCodec::saveToFile(const std::filesystem::path& filePath,
                              const std::vector<Booking>& bookings) {
    std::vector<const Booking*> pointers;
    pointers.reserve(bookings.size());
    for (const Booking& booking : bookings) {
        pointers.push_back(&booking);
    }
    saveToFile(filePath, pointers);
}

std::vector<Booking> BookingCodec::loadFromFile(const std::filesystem::path& filePath) {
    const std::optional<std::vector<std::string>> lines =
        codec_utils::readLinesFromCodecFile(filePath);
    if (!lines.has_value()) {
        return {};
    }
    return deserializeBookingLines(*lines);
}

} // namespace logistics
