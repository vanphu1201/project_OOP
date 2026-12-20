#include "domain/import/ImportValidator.h"
#include "domain/booking/Booking.h"
#include "domain/booking/Shipment.h"
#include "domain/customer/Customer.h"
#include "domain/customer/CustomerOperation.h"
#include "domain/documents/DebitNote.h"
#include "domain/fees/Tariff.h"
#include "domain/transport/Container.h"
#include "domain/transport/ContainerService.h"
#include "domain/transport/ShippingLine.h"
#include "domain/transport/ShippingRoute.h"
#include "fakes/FakeDataRepository.h"
#include "fakes/FakeClock.h"
#include "infrastructure/csv/CSVReader.h"
#include <filesystem>
#include <type_traits>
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

    FakeDataRepository repository;
    FakeClock clock(DateTime(2026, 12, 1));
    ContainerService containers(repository);
    repository.saveCustomer(Customer("KH01", "Customer", "0123456789"));
    containers.registerShippingLine("LINE01", "Line", {"ROUTE01"});
    containers.registerShippingRoute("ROUTE01", "Route", 120, {"LINE01"});
    ImportValidator validator(repository, clock);
    const auto fixtures = std::filesystem::path(__FILE__).parent_path().parent_path()
                              .parent_path().parent_path() / "fixtures";
    CSVReader reader;
    const auto bookingRows = reader.read((fixtures / "bookings.csv").string());
    const auto bookingResult = validator.validate(bookingRows, ImportKind::Booking);
    if (bookingResult.size() != 3 || bookingResult[0].status != ImportRowStatus::Valid ||
        bookingResult[1].status != ImportRowStatus::Invalid ||
        bookingResult[2].status != ImportRowStatus::Invalid || !repository.getAllBookings().empty())
        throw std::runtime_error("Booking fixture validation failed");
    const auto containerRows = reader.read((fixtures / "containers.csv").string());
    const auto containerResult = validator.validate(containerRows, ImportKind::Container);
    if (containerResult.size() != 6 || containerResult[0].status != ImportRowStatus::Valid ||
        containerResult[1].status != ImportRowStatus::Valid ||
        containerResult[2].status != ImportRowStatus::Invalid ||
        containerResult[3].status != ImportRowStatus::Invalid ||
        containerResult[4].status != ImportRowStatus::Invalid ||
        containerResult[5].status != ImportRowStatus::Invalid ||
        !repository.getAllContainers().empty())
        throw std::runtime_error("Container fixture validation failed");
    containers.registerContainer("CONT001");
    if (validator.validateRow(containerRows[1], ImportKind::Container).status != ImportRowStatus::Invalid)
        throw std::runtime_error("Validator failed repository duplicate check");
}
}
