#include "infrastructure/csv/CSVReader.h"
#include <fstream>
#include <filesystem>
#include <system_error>
#include <stdexcept>
#include <utility>

namespace logistics {
CsvRows CSVReader::read(const std::string& path) const {
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (!ec && size > kMaxFileBytes) throw std::runtime_error("CSV vuot gioi han 16 MiB");
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Khong mo duoc CSV: " + path);
    // Bỏ BOM UTF-8 nếu có.
    char bom[3]{};
    input.read(bom, 3);
    if (input.bad()) throw std::runtime_error("Loi doc CSV");
    const bool hasBom = input.gcount() == 3 && std::string(bom, 3) == "\xef\xbb\xbf";
    if (!hasBom) {
        input.clear();
        input.seekg(0);
        if (!input) throw std::runtime_error("Loi doc CSV");
    }

    CsvRows rows;
    CsvRow row{1, {}};
    std::string field;
    bool quoted = false, closedQuote = false, pending = false;
    std::size_t line = 1;
    char ch;
    std::size_t bytesRead = hasBom ? 3 : 0;
    auto countByte = [&] {
        if (++bytesRead > kMaxFileBytes) throw std::runtime_error("CSV vuot gioi han 16 MiB");
    };
    auto appendField = [&](char value) {
        if (field.size() >= kMaxFieldBytes) throw std::runtime_error("Truong CSV qua dai");
        field += value;
    };
    auto finishField = [&] {
        if (row.fields.size() >= kMaxFieldsPerRow) throw std::runtime_error("CSV qua nhieu cot");
        row.fields.push_back(std::move(field));
        field.clear();
        closedQuote = false;
    };
    auto finishRow = [&] {
        if (rows.size() >= kMaxRows) throw std::runtime_error("CSV qua nhieu dong");
        finishField();
        rows.push_back(std::move(row));
        row = CsvRow{line + 1, {}};
        pending = false;
    };
    while (input.get(ch)) {
        countByte();
        if (ch == '\0') throw std::runtime_error("CSV chua byte NUL");
        pending = true;
        if (ch == '\r') {
            if (input.peek() == '\n') { input.get(); countByte(); }
            ch = '\n';
        }
        if (quoted) {
            if (ch == '"') {
                if (input.peek() == '"') { input.get(); countByte(); appendField('"'); }
                else { quoted = false; closedQuote = true; }
            } else {
                appendField(ch);
                if (ch == '\n') ++line;
            }
        } else if (ch == ',') {
            finishField();
        } else if (ch == '\n') {
            finishRow();
            ++line;
        } else if (ch == '"' && field.empty() && !closedQuote) {
            quoted = true;
        } else {
            if (closedQuote || ch == '"')
                throw std::runtime_error("CSV sai dau ngoac kep, dong " + std::to_string(line));
            appendField(ch);
        }
    }
    if (input.bad() || (!input.eof() && input.fail())) throw std::runtime_error("Loi doc CSV");
    if (quoted) throw std::runtime_error("CSV chua dong ngoac kep, dong " + std::to_string(row.line));
    if (pending) finishRow();
    if (rows.empty()) throw std::runtime_error("CSV rong");
    return rows;
}
}
