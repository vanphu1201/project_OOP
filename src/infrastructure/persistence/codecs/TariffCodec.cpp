#include "infrastructure/persistence/codecs/TariffCodec.h"
#include "infrastructure/persistence/codecs/BookingCustomerCodecUtils.h"
#include <limits>
#include <iterator>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace logistics {
namespace {
using codec_utils::escapeCodecField;
using codec_utils::unescapeCodecField;
using codec_utils::splitEscapedCodecFields;
using codec_utils::parseStrictInt64;

int parseInt(std::string_view value) {
    const auto number = parseStrictInt64(value);
    if (number < 0 || number > std::numeric_limits<int>::max())
        throw std::runtime_error("Gia tri int bieu phi ngoai pham vi");
    return static_cast<int>(number);
}

std::optional<int> parseOptionalInt(std::string_view value) {
    if (value.empty()) return std::nullopt;
    return parseInt(value);
}

DateTime parseTime(std::string_view value) {
    if (value.size() != 19) throw std::runtime_error("Moc hieu luc sai dinh dang");
    return DateTime::parse(value);
}

std::string intField(std::optional<int> number) {
    return number ? std::to_string(*number) : "";
}

void appendItem(std::string& list, const std::string& item) {
    if (!list.empty()) list += ';';
    list += item;
}

std::string serializeTiers(const std::vector<DemDetTier>& tiers) {
    std::string list;
    for (const auto& tier : tiers)
        appendItem(list, std::to_string(tier.getStartDay()) + "," +
                   intField(tier.getEndDay()) + "," +
                   std::to_string(tier.getDailyRate().getValue()));
    return list;
}

std::vector<DemDetTier> parseTiers(const std::string& field) {
    std::vector<DemDetTier> result;
    if (field.empty()) return result;
    for (const auto& item : splitEscapedCodecFields(field, ';')) {
        const auto parts = splitEscapedCodecFields(item, ',');
        if (parts.size() != 3) throw std::runtime_error("Bac DEM/DET sai cau truc");
        result.emplace_back(parseInt(parts[0]), parseOptionalInt(parts[1]),
                            Money(parseStrictInt64(parts[2])));
    }
    return result;
}

std::map<SurchargeType, Money> parseSurcharges(const std::string& field) {
    std::map<SurchargeType, Money> rates;
    if (field.empty()) return rates;
    for (const auto& item : splitEscapedCodecFields(field, ';')) {
        const auto parts = splitEscapedCodecFields(item, ',');
        if (parts.size() != 2) throw std::runtime_error("Phu phi sai cau truc");
        const auto type = parseSurchargeType(unescapeCodecField(parts[0]));
        if (!type) throw std::runtime_error("Loai phu phi khong hop le");
        if (!rates.emplace(*type, Money(parseStrictInt64(parts[1]))).second)
            throw std::runtime_error("Trung loai phu phi");
    }
    return rates;
}

std::vector<CancellationRate> parseCancellations(const std::string& field) {
    std::vector<CancellationRate> rates;
    if (field.empty()) return rates;
    for (const auto& item : splitEscapedCodecFields(field, ';')) {
        const auto parts = splitEscapedCodecFields(item, ',');
        if (parts.size() != 2) throw std::runtime_error("Phi huy sai cau truc");
        rates.push_back({parseStrictInt64(parts[0]), Money(parseStrictInt64(parts[1]))});
    }
    return rates;
}

using Periods = std::map<std::pair<std::string, std::string>, std::map<DateTime, DateTime>>;

void checkPeriod(Periods& seen, const Tariff& tariff) {
    auto& periods = seen[{tariff.getShippingLineId(), tariff.getRouteId()}];
    const auto start = tariff.getEffectiveFrom();
    const auto end = tariff.getEffectiveTo();
    const auto next = periods.lower_bound(start);
    if (next != periods.end() && next->first < end)
        throw std::runtime_error("Trung hoac chong hieu luc bieu phi");
    if (next != periods.begin() && std::prev(next)->second > start)
        throw std::runtime_error("Trung hoac chong hieu luc bieu phi");
    periods.emplace(start, end);
}

std::vector<Tariff> parseLines(const std::vector<std::string>& lines) {
    std::vector<Tariff> result;
    Periods seen;
    for (const auto& line : lines) {
        auto tariff = TariffCodec::deserializeLine(line);
        checkPeriod(seen, tariff);
        result.push_back(std::move(tariff));
    }
    return result;
}

std::vector<const Tariff*> pointersOf(const std::vector<Tariff>& tariffs) {
    std::vector<const Tariff*> pointers;
    pointers.reserve(tariffs.size());
    for (const auto& tariff : tariffs) pointers.push_back(&tariff);
    return pointers;
}
}

std::string TariffCodec::serializeLine(const Tariff& tariff) {
    std::string surcharges;
    for (const auto& item : tariff.getSurchargeRates())
        appendItem(surcharges, escapeCodecField(toString(item.first)) + "," +
                   std::to_string(item.second.getValue()));
    std::string cancellations;
    for (const auto& item : tariff.getCancellationRates())
        appendItem(cancellations, std::to_string(item.minHoursBeforeCutOff) + "," +
                   std::to_string(item.amount.getValue()));

    const auto freight = tariff.getFreightRate();
    return escapeCodecField(tariff.getShippingLineId()) + "|" +
           escapeCodecField(tariff.getRouteId()) + "|" +
           tariff.getEffectiveFrom().toString() + "|" + tariff.getEffectiveTo().toString() + "|" +
           (freight ? std::to_string(freight->getValue()) : "") + "|" +
           intField(tariff.getFreeDays(FeeType::DEM)) + "|" +
           intField(tariff.getFreeDays(FeeType::DET)) + "|" +
           serializeTiers(tariff.getTiers(FeeType::DEM)) + "|" +
           serializeTiers(tariff.getTiers(FeeType::DET)) + "|" +
           surcharges + "|" + cancellations;
}

Tariff TariffCodec::deserializeLine(std::string_view line) {
    if (line.substr(0, 3) == "\xef\xbb\xbf") line.remove_prefix(3);
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    if (line.find('\0') != std::string_view::npos ||
        line.find('\n') != std::string_view::npos ||
        line.find('\r') != std::string_view::npos)
        throw std::runtime_error("Dong bieu phi chua ky tu khong hop le");
    const auto f = splitEscapedCodecFields(line, '|');
    if (f.size() != 11) throw std::runtime_error("Bieu phi phai co 11 truong");
    std::optional<Money> freight;
    if (!f[4].empty()) freight.emplace(parseStrictInt64(f[4]));
    const auto lineId = unescapeCodecField(f[0]);
    const auto routeId = unescapeCodecField(f[1]);
    Tariff tariff(lineId, routeId, parseTime(f[2]), parseTime(f[3]), freight,
                  parseOptionalInt(f[5]), parseOptionalInt(f[6]),
                  parseTiers(f[7]), parseTiers(f[8]), parseSurcharges(f[9]), parseCancellations(f[10]));
    if (tariff.getShippingLineId() != lineId || tariff.getRouteId() != routeId)
        throw std::runtime_error("Ma bieu phi chua chuan hoa");
    return tariff;
}

void TariffCodec::writeAll(std::ostream& out, const std::vector<const Tariff*>& tariffs) {
    Periods seen;
    for (const auto* tariff : tariffs) {
        if (!tariff) throw std::invalid_argument("TariffCodec nhan con tro null");
        checkPeriod(seen, *tariff);
    }
    for (const auto* tariff : tariffs) out << serializeLine(*tariff) << '\n';
    if (!out.good()) throw std::runtime_error("Loi ghi bieu phi");
}

void TariffCodec::writeAll(std::ostream& out, const std::vector<Tariff>& tariffs) {
    writeAll(out, pointersOf(tariffs));
}

std::vector<Tariff> TariffCodec::readAll(std::istream& in) {
    return parseLines(codec_utils::readNonEmptyCodecLines(in));
}

void TariffCodec::saveToFile(const std::filesystem::path& path, const std::vector<const Tariff*>& tariffs) {
    std::ostringstream content;
    writeAll(content, tariffs);
    codec_utils::writeFileAtomically(path, content.str());
}

void TariffCodec::saveToFile(const std::filesystem::path& path, const std::vector<Tariff>& tariffs) {
    saveToFile(path, pointersOf(tariffs));
}

std::vector<Tariff> TariffCodec::loadFromFile(const std::filesystem::path& path) {
    const auto lines = codec_utils::readLinesFromCodecFile(path);
    return lines ? parseLines(*lines) : std::vector<Tariff>{};
}

}
