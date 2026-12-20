#include "domain/import/ImportValidator.h"
#include <stdexcept>
#include <exception>

namespace logistics {
void testImportValidator() {
    const CsvRow valid{2, {"REQ1", "KH1", "L", "R", "2028-02-29 12:00:00", "Rice|10;Rice|20"}};
    const auto result = ImportValidator::parseBooking(valid);
    if (result.requestId != "REQ1" || result.cargoItems.size() != 2 ||
        result.cutOffTime != DateTime(2028, 2, 29, 12, 0, 0))
        throw std::runtime_error("ImportValidator valid booking failed");
    auto rejects = [](CsvRow row) {
        bool rejected = false;
        try {
            (void)ImportValidator::parseBooking(row);
        } catch (const std::exception&) {
            rejected = true;
        }
        if (!rejected) throw std::runtime_error("ImportValidator accepted invalid booking");
    };
    auto wrongDate = valid;
    wrongDate.fields[4] = "2027-02-29 12:00:00";
    rejects(wrongDate);
    auto wrongFormat = valid;
    wrongFormat.fields[4] = "2028-02-29T12:00:00";
    rejects(wrongFormat);
    wrongFormat.fields[4] = "2028-02-29";
    rejects(wrongFormat);
    auto wrongMoney = valid;
    wrongMoney.fields[5] = "Rice|-1";
    rejects(wrongMoney);
    auto overflow = valid;
    overflow.fields[5] = "Rice|9223372036854775807;Rice|1";
    rejects(overflow);
    auto missing = valid;
    missing.fields.pop_back();
    rejects(missing);
}
}
