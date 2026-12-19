#include "infrastructure/logging/FileAuditLogger.h"

#include <cctype>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <utility>

namespace logistics {

namespace {

bool isBlank(const std::string& value) noexcept {
    if (value.empty()) {
        return true;
    }
    for (unsigned char ch : value) {
        if (!std::isspace(ch)) {
            return false;
        }
    }
    return true;
}

// Escape các ký tự phân cách để mỗi bản ghi luôn nằm gọn trên một dòng và đọc lại không mất dữ liệu.
std::string escapeField(const std::string& input) {
    std::string out;
    out.reserve(input.size());
    for (char ch : input) {
        switch (ch) {
            case '\\': out += "\\\\"; break;
            case '|':  out += "\\|";  break;
            case ';':  out += "\\;";  break;
            case ',':  out += "\\,";  break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            default:   out += ch;     break;
        }
    }
    return out;
}

std::string unescapeField(const std::string& input) {
    std::string out;
    out.reserve(input.size());
    for (std::size_t i = 0; i < input.size(); ++i) {
        if (input[i] == '\\' && i + 1 < input.size()) {
            ++i;
            switch (input[i]) {
                case '\\': out += '\\'; break;
                case '|':  out += '|';  break;
                case ';':  out += ';';  break;
                case ',':  out += ',';  break;
                case 'n':  out += '\n'; break;
                case 'r':  out += '\r'; break;
                default:
                    throw std::runtime_error("Corrupted audit log escape sequence");
            }
        } else {
            out += input[i];
        }
    }
    return out;
}

// Tách chuỗi theo delimiter nhưng bỏ qua delimiter đã được escape bằng '\'.
std::vector<std::string> splitEscaped(const std::string& input, char delimiter) {
    std::vector<std::string> parts;
    std::string current;
    bool escaped = false;
    for (char ch : input) {
        if (escaped) {
            current += '\\';
            current += ch;
            escaped = false;
        } else if (ch == '\\') {
            escaped = true;
        } else if (ch == delimiter) {
            parts.push_back(std::move(current));
            current.clear();
        } else {
            current += ch;
        }
    }
    if (escaped) {
        throw std::runtime_error("Corrupted audit log trailing backslash");
    }
    parts.push_back(std::move(current));
    return parts;
}

std::string serializeEntry(const AuditLogEntry& entry) {
    std::string line;
    line += escapeField(entry.roleCode());
    line += '|';
    line += escapeField(entry.timestamp().toString());
    line += '|';
    line += escapeField(entry.operationType());
    line += '|';
    line += escapeField(entry.correlationId());
    line += '|';
    line += std::to_string(static_cast<int>(entry.actionKind()));
    line += '|';
    line += (entry.succeeded() ? "1" : "0");
    line += '|';
    line += escapeField(entry.rejectionReason());
    line += '|';

    const auto& items = entry.affectedObjects();
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i > 0) {
            line += ';';
        }
        line += escapeField(items[i].objectType());
        line += ',';
        line += escapeField(items[i].objectId());
        line += ',';
        line += escapeField(items[i].beforeValue());
        line += ',';
        line += escapeField(items[i].afterValue());
    }
    return line;
}

AuditActionKind parseActionKind(const std::string& token) {
    if (token == "0") return AuditActionKind::Create;
    if (token == "1") return AuditActionKind::Update;
    if (token == "2") return AuditActionKind::Delete;
    if (token == "3") return AuditActionKind::Replace;
    if (token == "4") return AuditActionKind::Reject;
    throw std::runtime_error("Corrupted audit log actionKind");
}

AuditLogEntry deserializeEntry(const std::string& line) {
    const auto fields = splitEscaped(line, '|');
    if (fields.size() != 8) {
        throw std::runtime_error("Corrupted audit log line: expected 8 fields");
    }

    const std::string roleCode = unescapeField(fields[0]);
    const DateTime timestamp = DateTime::parse(unescapeField(fields[1]));
    const std::string operationType = unescapeField(fields[2]);
    const std::string correlationId = unescapeField(fields[3]);
    const AuditActionKind actionKind = parseActionKind(fields[4]);

    if (fields[5] != "0" && fields[5] != "1") {
        throw std::runtime_error("Corrupted audit log succeeded flag");
    }
    const bool succeeded = (fields[5] == "1");
    const std::string rejectionReason = unescapeField(fields[6]);

    const auto rawItems = splitEscaped(fields[7], ';');
    std::vector<AffectedObjectChange> affectedObjects;
    affectedObjects.reserve(rawItems.size());
    for (const auto& rawItem : rawItems) {
        const auto parts = splitEscaped(rawItem, ',');
        if (parts.size() != 4) {
            throw std::runtime_error("Corrupted audit log affected object record");
        }
        affectedObjects.emplace_back(
            unescapeField(parts[0]),
            unescapeField(parts[1]),
            unescapeField(parts[2]),
            unescapeField(parts[3])
        );
    }

    return AuditLogEntry(
        roleCode,
        timestamp,
        operationType,
        correlationId,
        actionKind,
        std::move(affectedObjects),
        succeeded,
        rejectionReason
    );
}

bool containsObjectId(const AuditLogEntry& entry, const std::string& objectId) noexcept {
    for (const auto& item : entry.affectedObjects()) {
        if (item.objectId() == objectId) {
            return true;
        }
    }
    return false;
}

} // namespace

FileAuditLogger::FileAuditLogger(std::string filePath)
    : filePath_(std::move(filePath)) {
    if (isBlank(filePath_)) {
        throw std::invalid_argument("FileAuditLogger filePath must not be blank");
    }
}

bool FileAuditLogger::append(const AuditLogEntry& entry) {
    try {
        // RAII: std::ofstream tự đóng khi kết thúc hàm kể cả nếu có ngoại lệ.
        std::ofstream out(filePath_, std::ios::out | std::ios::app);
        if (!out.is_open()) {
            return false;
        }
        out << serializeEntry(entry) << '\n';
        out.flush();
        return out.good();
    } catch (...) {
        return false;
    }
}

std::vector<AuditLogEntry> FileAuditLogger::readAll() const {
    if (!std::filesystem::exists(filePath_)) {
        return {};
    }

    // RAII: std::ifstream tự đóng khi kết thúc hàm kể cả nếu gặp lỗi parse/ngoại lệ.
    std::ifstream in(filePath_, std::ios::in);
    if (!in.is_open()) {
        throw std::runtime_error("FileAuditLogger failed to open log file for reading");
    }

    std::vector<AuditLogEntry> entries;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        entries.push_back(deserializeEntry(line));
    }
    return entries;
}

std::vector<AuditLogEntry> FileAuditLogger::findByCorrelationId(const std::string& correlationId) const {
    std::vector<AuditLogEntry> matches;
    for (const auto& entry : readAll()) {
        if (entry.correlationId() == correlationId) {
            matches.push_back(entry);
        }
    }
    return matches;
}

std::vector<AuditLogEntry> FileAuditLogger::findByObjectId(const std::string& objectId) const {
    std::vector<AuditLogEntry> matches;
    for (const auto& entry : readAll()) {
        if (containsObjectId(entry, objectId)) {
            matches.push_back(entry);
        }
    }
    return matches;
}

const std::string& FileAuditLogger::filePath() const noexcept {
    return filePath_;
}

} // namespace logistics
