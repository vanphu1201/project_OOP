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
    std::filesystem::remove(file);
}
}
