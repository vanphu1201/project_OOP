#include "presentation/import/ImportMenu.h"
#include "domain/audit/AuditLog.h"
#include "domain/booking/BookingShipmentService.h"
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
#include "fakes/FakeAuditLogger.h"
#include "fakes/FakeCsvReader.h"
#include <sstream>
#include <stdexcept>

namespace logistics {
void testImportMenu() {
    FakeDataRepository repository;
    FakeClock clock(DateTime(2026, 12, 1));
    FakeAuditLogger logger;
    AuditLog audit(clock, logger);
    ContainerService containers(repository);
    BookingShipmentService bookings(repository, clock, audit);
    FakeCsvReader reader;
    ImportValidator validator(repository, clock);
    ImportService service(reader, validator, containers, bookings, audit);
    ImportMenu menu(service);
    reader.addFile("a.csv", {{1, {"containerId", "status"}}, {2, {"A1", "Available"}}});
    reader.addFile("b.csv", {{1, {"containerId", "status"}}, {2, {"B1", "Available"}}});
    std::ostringstream out;
    std::istringstream crlf("1\r\na.csv\r\ny\r\n");
    menu.run("NVDH", crlf, out);
    if (!repository.existsContainer("A1")) throw std::runtime_error("ImportMenu CRLF failed");
    std::istringstream eof("1\r\nb.csv\r\n");
    menu.run("NVDH", eof, out);
    if (repository.existsContainer("B1")) throw std::runtime_error("ImportMenu saved on EOF");
    std::istringstream empty;
    menu.run("NVDH", empty, out);
}
}
