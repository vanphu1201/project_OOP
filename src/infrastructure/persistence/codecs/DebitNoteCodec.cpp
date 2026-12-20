#include "infrastructure/persistence/codecs/DebitNoteCodec.h"

#include "domain/common/DateTime.h"
#include "domain/fees/Money.h"

#include <cctype>
#include <cstdint>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace logistics {

namespace {

std::string escapeField(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    for (char ch : raw) {
        switch (ch) {
            case '\\': out += "\\\\"; break;
            case '|':  out += "\\|";  break;
            case ';':  out += "\\;";  break;
            case ',':  out += "\\,";  break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            default:   out.push_back(ch); break;
        }
    }
    return out;
}

std::string unescapeField(std::string_view encoded) {
    std::string out;
    out.reserve(encoded.size());
    for (std::size_t i = 0; i < encoded.size(); ++i) {
        if (encoded[i] == '\\') {
            if (i + 1 >= encoded.size()) {
                throw std::invalid_argument("DebitNoteCodec: trailing escape character");
            }
            ++i;
            switch (encoded[i]) {
                case '\\': out.push_back('\\'); break;
                case '|':  out.push_back('|');  break;
                case ';':  out.push_back(';');  break;
                case ',':  out.push_back(',');  break;
                case 'n':  out.push_back('\n'); break;
                case 'r':  out.push_back('\r'); break;
                default:
                    throw std::invalid_argument("DebitNoteCodec: unknown escape sequence");
            }
        } else {
            out.push_back(encoded[i]);
        }
    }
    return out;
}

std::vector<std::string> splitEscaped(std::string_view text, char delimiter) {
    std::vector<std::string> parts;
    std::string current;
    bool escaped = false;
    for (char ch : text) {
        if (escaped) {
            current.push_back('\\');
            current.push_back(ch);
            escaped = false;
        } else if (ch == '\\') {
            escaped = true;
        } else if (ch == delimiter) {
            parts.push_back(std::move(current));
            current.clear();
        } else {
            current.push_back(ch);
        }
    }
    if (escaped) {
        throw std::invalid_argument("DebitNoteCodec: trailing backslash in record");
    }
    parts.push_back(std::move(current));
    return parts;
}

std::int64_t parseInt64Strict(std::string_view raw, const char* fieldName) {
    if (raw.empty()) {
        throw std::invalid_argument(std::string("DebitNoteCodec: empty integer field ") + fieldName);
    }
    if (std::isspace(static_cast<unsigned char>(raw.front())) != 0 || raw.front() == '+') {
        throw std::invalid_argument(std::string("DebitNoteCodec: invalid prefix in ") + fieldName);
    }
    std::string s(raw);
    std::size_t pos = 0;
    long long val = 0;
    try {
        val = std::stoll(s, &pos, 10);
    } catch (const std::exception&) {
        throw std::invalid_argument(std::string("DebitNoteCodec: invalid integer field ") + fieldName);
    }
    if (pos != s.size()) {
        throw std::invalid_argument(std::string("DebitNoteCodec: trailing chars in ") + fieldName);
    }
    return static_cast<std::int64_t>(val);
}

std::string stripCrAndBom(std::string_view line) {
    if (line.size() >= 3 &&
        static_cast<unsigned char>(line[0]) == 0xEF &&
        static_cast<unsigned char>(line[1]) == 0xBB &&
        static_cast<unsigned char>(line[2]) == 0xBF) {
        line.remove_prefix(3);
    }
    if (!line.empty() && line.back() == '\r') {
        line.remove_suffix(1);
    }
    return std::string(line);
}

void removeTempQuietly(const std::filesystem::path& tempPath) noexcept {
    std::error_code ec;
    std::filesystem::remove(tempPath, ec);
}

} // namespace

std::string DebitNoteCodec::serializeLine(const DebitNote& debitNote) {
    std::ostringstream oss;
    oss << escapeField(debitNote.debitNoteId()) << '|'
        << escapeField(debitNote.shipmentId()) << '|'
        << debitNoteStatusToString(debitNote.status()) << '|'
        << debitNote.createdAt().toString() << '|'
        << (debitNote.issuedAt().has_value() ? debitNote.issuedAt()->toString() : "") << '|'
        << (debitNote.sourceDraftId().has_value() ? escapeField(*debitNote.sourceDraftId()) : "") << '|';

    const auto& items = debitNote.feeItems();
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i > 0) oss << ';';
        oss << escapeField(items[i].feeItemId()) << ','
            << escapeField(items[i].label()) << ','
            << items[i].amount().getValue();
    }
    oss << '|';

    const auto& adjs = debitNote.adjustments();
    for (std::size_t i = 0; i < adjs.size(); ++i) {
        if (i > 0) oss << ';';
        oss << escapeField(adjs[i].adjustmentId()) << ','
            << escapeField(adjs[i].debitNoteId()) << ','
            << escapeField(adjs[i].feeItemId()) << ','
            << adjs[i].adjustmentAmount() << ','
            << escapeField(adjs[i].reason()) << ','
            << adjs[i].createdAt().toString();
    }

    return oss.str();
}

std::unique_ptr<DebitNote> DebitNoteCodec::deserializeLine(std::string_view line) {
    const std::string cleaned = stripCrAndBom(line);
    const auto fields = splitEscaped(cleaned, '|');
    if (fields.size() != 8) {
        throw std::invalid_argument("DebitNoteCodec: expected 8 pipe-delimited fields");
    }

    const std::string debitNoteId = unescapeField(fields[0]);
    const std::string shipmentId = unescapeField(fields[1]);
    const auto parsedStatus = parseDebitNoteStatus(fields[2]);
    if (!parsedStatus.has_value()) {
        throw std::invalid_argument("DebitNoteCodec: invalid DebitNoteStatus");
    }
    const DateTime createdAt = DateTime::parse(fields[3]);
    const std::string& issuedAtRaw = fields[4];
    const std::string sourceDraftId = unescapeField(fields[5]);

    if (fields[6].empty()) {
        throw std::invalid_argument("DebitNoteCodec: feeItems must not be empty");
    }
    std::vector<DebitNoteFeeItem> feeItems;
    for (const std::string& itemToken : splitEscaped(fields[6], ';')) {
        const auto sub = splitEscaped(itemToken, ',');
        if (sub.size() != 3) {
            throw std::invalid_argument("DebitNoteCodec: feeItem must have 3 fields");
        }
        feeItems.emplace_back(
            unescapeField(sub[0]),
            unescapeField(sub[1]),
            Money(parseInt64Strict(sub[2], "feeItem.amount"))
        );
    }

    const bool isIssued = (*parsedStatus == DebitNoteStatus::Issued);
    if (isIssued && (issuedAtRaw.empty() || sourceDraftId.empty())) {
        throw std::invalid_argument("DebitNoteCodec: Issued DebitNote requires issuedAt and sourceDraftId");
    }
    if (!isIssued && (!issuedAtRaw.empty() || !sourceDraftId.empty())) {
        throw std::invalid_argument("DebitNoteCodec: Draft DebitNote must not have issuedAt or sourceDraftId");
    }

    const std::string workingDraftId = isIssued ? sourceDraftId : debitNoteId;
    auto draft = std::make_unique<DebitNote>(workingDraftId, shipmentId, createdAt, feeItems);

    if (!fields[7].empty()) {
        for (const std::string& adjToken : splitEscaped(fields[7], ';')) {
            const auto sub = splitEscaped(adjToken, ',');
            if (sub.size() != 6) {
                throw std::invalid_argument("DebitNoteCodec: adjustment must have 6 fields");
            }
            const std::string adjId = unescapeField(sub[0]);
            const std::string adjDnId = unescapeField(sub[1]);
            const std::string feeItemId = unescapeField(sub[2]);
            const std::int64_t delta = parseInt64Strict(sub[3], "adjustment.amount");
            const std::string reason = unescapeField(sub[4]);
            const DateTime adjCreatedAt = DateTime::parse(sub[5]);

            const DebitNoteFeeItem* feeItem = draft->findFeeItem(feeItemId);
            if (feeItem == nullptr) {
                throw std::invalid_argument("DebitNoteCodec: adjustment references unknown feeItemId");
            }
            AdjustmentNote note(adjId, adjDnId, feeItemId, delta, feeItem->amount(), reason, adjCreatedAt);
            draft->addAdjustment(note);
        }
    }

    if (!isIssued) {
        return draft;
    }

    const DateTime issuedAt = DateTime::parse(issuedAtRaw);
    return std::make_unique<DebitNote>(draft->createIssuedSnapshot(debitNoteId, issuedAt));
}

void DebitNoteCodec::writeAll(std::ostream& out, const std::vector<const DebitNote*>& debitNotes) {
    for (const DebitNote* dn : debitNotes) {
        if (dn == nullptr) {
            throw std::invalid_argument("DebitNoteCodec::writeAll received nullptr");
        }
        out << serializeLine(*dn) << '\n';
    }
    if (!out.good()) {
        throw std::runtime_error("DebitNoteCodec::writeAll stream write error");
    }
}

std::vector<std::unique_ptr<DebitNote>> DebitNoteCodec::readAll(std::istream& in) {
    std::vector<std::unique_ptr<DebitNote>> result;
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line == "\r") {
            continue;
        }
        result.push_back(deserializeLine(line));
    }
    if (in.bad()) {
        throw std::runtime_error("DebitNoteCodec::readAll stream read error");
    }
    return result;
}

void DebitNoteCodec::saveToFile(const std::filesystem::path& filePath,
                                const std::vector<const DebitNote*>& debitNotes) {
    if (filePath.empty()) {
        throw std::runtime_error("DebitNoteCodec::saveToFile path must not be empty");
    }
    std::error_code ec;
    if (std::filesystem::is_directory(filePath, ec)) {
        throw std::runtime_error("DebitNoteCodec::saveToFile target path is a directory");
    }
    if (filePath.has_parent_path()) {
        std::filesystem::create_directories(filePath.parent_path(), ec);
        if (ec) {
            throw std::runtime_error("DebitNoteCodec::saveToFile cannot create parent directory");
        }
    }

    std::filesystem::path tempPath = filePath;
    tempPath += ".tmp";
    try {
        std::ofstream ofs(tempPath, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) {
            throw std::runtime_error("DebitNoteCodec::saveToFile cannot open temp file");
        }
        writeAll(ofs, debitNotes);
        ofs.flush();
        if (!ofs.good()) {
            throw std::runtime_error("DebitNoteCodec::saveToFile failed to flush temp file");
        }
    } catch (...) {
        removeTempQuietly(tempPath);
        throw;
    }

#ifdef _WIN32
    if (!MoveFileExW(tempPath.wstring().c_str(),
                     filePath.wstring().c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        removeTempQuietly(tempPath);
        throw std::runtime_error("DebitNoteCodec::saveToFile atomic replace failed");
    }
#else
    std::filesystem::rename(tempPath, filePath, ec);
    if (ec) {
        removeTempQuietly(tempPath);
        throw std::runtime_error("DebitNoteCodec::saveToFile atomic replace failed");
    }
#endif
}

std::vector<std::unique_ptr<DebitNote>> DebitNoteCodec::loadFromFile(const std::filesystem::path& filePath) {
    std::error_code ec;
    if (!std::filesystem::exists(filePath, ec) || ec) {
        return {};
    }
    std::ifstream ifs(filePath, std::ios::binary);
    if (!ifs.is_open()) {
        throw std::runtime_error("DebitNoteCodec::loadFromFile cannot open file");
    }
    return readAll(ifs);
}

} // namespace logistics
