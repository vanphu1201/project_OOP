#include "fakes/FakeCsvReader.h"
#include <stdexcept>
#include <exception>
namespace logistics {
void testFakeCsvReader() {
    FakeCsvReader reader;
    reader.addFile("test", {{1, {"one"}}});
    auto rows = reader.read("test");
    rows[0].fields[0] = "changed";
    if (reader.read("test")[0].fields[0] != "one") throw std::runtime_error("FakeCsvReader aliasing");
    bool rejected = false;
    try { (void)reader.read("missing"); } catch (const std::exception&) { rejected = true; }
    if (!rejected) throw std::runtime_error("FakeCsvReader missing file accepted");
}
}
