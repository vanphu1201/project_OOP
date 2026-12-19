#include "infrastructure/csv/CSVReader.h"
#include <fstream>
#include <stdexcept>
#include <utility>

namespace logistics {
CsvRows CSVReader::read(const std::string& path) const {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Khong mo duoc CSV: " + path);
    // Bỏ BOM UTF-8 nếu có.
    char bom[3]{};
    input.read(bom, 3);
    if (input.bad()) throw std::runtime_error("Loi doc CSV");
    if (input.gcount() != 3 || std::string(bom, 3) != "\xef\xbb\xbf") {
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
    auto finishField = [&] {
        row.fields.push_back(field);
        field.clear();
        closedQuote = false;
    };
    auto finishRow = [&] {
        finishField();
        rows.push_back(std::move(row));
        row = CsvRow{line + 1, {}};
        pending = false;
    };
    while (input.get(ch)) {
        pending = true;
        if (ch == '\r') {
            if (input.peek() == '\n') input.get();
            ch = '\n';
        }
        if (quoted) {
            if (ch == '"') {
                if (input.peek() == '"') { input.get(); field += '"'; }
                else { quoted = false; closedQuote = true; }
            } else {
                field += ch;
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
            field += ch;
        }
    }
    if (input.bad() || (!input.eof() && input.fail())) throw std::runtime_error("Loi doc CSV");
    if (quoted) throw std::runtime_error("CSV chua dong ngoac kep, dong " + std::to_string(row.line));
    if (pending) finishRow();
    if (rows.empty()) throw std::runtime_error("CSV rong");
    return rows;
}
}
