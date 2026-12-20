#include "infrastructure/csv/CSVReader.h"
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <exception>
namespace logistics {
void testCSVReader(const std::filesystem::path& folder) {
    auto file = folder / "reader.csv";
    { std::ofstream out(file, std::ios::binary); out << "\xef\xbb\xbf" "id,name\r\nA,\"x,y\"\r\nB,\"q\"\"z\nnext\"\nC,last"; }
    CSVReader reader;
    const auto rows = reader.read(file.string());
    if (rows.size() != 4 || rows[1].fields[1] != "x,y" ||
        rows[2].fields[1] != "q\"z\nnext" || rows[3].line != 5)
        throw std::runtime_error("CSVReaderTest failed");
    { std::ofstream out(file); out << "a,\"unterminated"; }
    bool rejected = false;
    try { (void)reader.read(file.string()); } catch (const std::exception&) { rejected = true; }
    if (!rejected) throw std::runtime_error("CSVReader malformed accepted");
    auto reject = [&](const char* message) {
        try { (void)reader.read(file.string()); }
        catch (const std::runtime_error&) { return; }
        throw std::runtime_error(message);
    };
    { std::ofstream out(file, std::ios::binary); out << "a,"; out.put('\0'); out << "b"; }
    reject("CSVReader accepted NUL");
    { std::ofstream out(file, std::ios::binary); out << std::string(CSVReader::kMaxFieldBytes + 1, 'a'); }
    reject("CSVReader accepted oversized field");
    { std::ofstream out(file, std::ios::binary); out << std::string(CSVReader::kMaxFieldsPerRow, ','); }
    reject("CSVReader accepted too many columns");
    { std::ofstream out(file, std::ios::binary);
      for (std::size_t i = 0; i <= CSVReader::kMaxRows; ++i) out << "a\n"; }
    reject("CSVReader accepted too many rows");
    { std::ofstream out(file, std::ios::binary);
      out.seekp(static_cast<std::streamoff>(CSVReader::kMaxFileBytes)); out.put('a'); }
    reject("CSVReader accepted oversized file");
    std::filesystem::remove(file);
}
}
