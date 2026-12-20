#include "domain/import/ImportService.h"
#include "domain/audit/AuditLog.h"
#include "domain/booking/BookingShipmentService.h"
#include "domain/customer/Customer.h"
#include "domain/customer/CustomerOperation.h"
#include "domain/customer/CustomerOperationService.h"
#include "domain/documents/DebitNote.h"
#include "domain/fees/Tariff.h"
#include "domain/transport/Container.h"
#include "domain/transport/ContainerService.h"
#include "domain/transport/ShippingLine.h"
#include "domain/transport/ShippingRoute.h"
#include "fakes/FakeAuditLogger.h"
#include "fakes/FakeClock.h"
#include "fakes/FakeCsvReader.h"
#include "fakes/FakeDataRepository.h"
#include <stdexcept>
#include <type_traits>

namespace logistics {
namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
}

void testImportService() {
    static_assert(!std::is_copy_constructible_v<ImportService>);
    static_assert(!std::is_copy_assignable_v<ImportService>);
    static_assert(!std::is_move_constructible_v<ImportService>);
    static_assert(!std::is_move_assignable_v<ImportService>);

    FakeDataRepository repository;
    FakeClock clock(DateTime(2026, 12, 1));
    FakeAuditLogger logger;
    AuditLog audit(clock, logger);
    ContainerService containers(repository);
    CustomerOperationService operations(repository, audit);
    BookingShipmentService bookings(repository, clock, audit, &operations);
    FakeCsvReader reader;
    ImportValidator validator(repository, clock);
    ImportService service(reader, validator, containers, bookings, audit);

    repository.saveCustomer(Customer("KH1", "Customer", "0123456789"));
    containers.registerShippingLine("L", "Line", {"R"});
    containers.registerShippingRoute("R", "Route", 120, {"L"});

    reader.addFile("containers", {{1, {"containerId", "status"}},
        {2, {"C1", "Available"}}, {3, {"C2", "OutOfService"}}, {4, {"C3", "InUse"}}});
    auto preview = service.previewImport("NVDH", ImportKind::Container, "containers");
    require(preview.getStatus() == ImportStatus::Preview &&
            preview.getCounts().validRows == 2 && !repository.existsContainer("C1"),
            "Container preview changed data");
    auto report = service.confirmImport("NVDH", true);
    require(report.getStatus() == ImportStatus::Completed &&
            report.getCounts().importedRows == 2 && report.getCounts().invalidRows == 1 &&
            repository.findContainerById("C1")->isAvailable() &&
            repository.findContainerById("C2")->isOutOfService() &&
            !repository.existsContainer("C3"), "Container import failed");

    reader.addFile("bookings", {{1, {"requestId", "customerId", "shippingLineId",
                                    "routeId", "cutOffTime", "cargoItems"}},
        {2, {"REQ1", "KH1", "L", "R", "2026-12-03 12:00:00", "Rice|100"}},
        {3, {"REQ2", "KH1", "L", "R", "2026-12-04 12:00:00", "Tea|200"}}});
    preview = service.previewImport("NVDH", ImportKind::Booking, "bookings");
    require(preview.getCounts().validRows == 2 && repository.getAllBookings().empty(),
            "Booking preview changed data");
    report = service.confirmImport("NVDH", false);
    require(report.getStatus() == ImportStatus::Cancelled && repository.getAllBookings().empty(),
            "Cancel created booking");

    require(service.previewImport("NVCT", ImportKind::Booking, "bookings").getStatus() ==
            ImportStatus::Rejected, "Unauthorized preview accepted");
    service.previewImport("NVDH", ImportKind::Booking, "bookings");
    repository.setFailOnCommit(true);
    report = service.confirmImport("NVDH", true);
    repository.setFailOnCommit(false);
    require(report.getCounts().importedRows == 0 && report.getCounts().invalidRows == 2 &&
            repository.getAllBookings().empty() && repository.getAllShipments().empty() &&
            repository.getAllCustomerOperations().empty(), "Booking rollback failed");

    service.previewImport("NVDH", ImportKind::Booking, "bookings");
    report = service.confirmImport("NVDH", true);
    require(report.getStatus() == ImportStatus::Completed && report.getCounts().importedRows == 2 &&
            repository.getAllBookings().size() == 2 && repository.getAllShipments().size() == 2 &&
            repository.getAllCustomerOperations().size() == 2, "Booking or CustomerOperation import failed");
    for (const auto& row : report.getRows()) {
        require(repository.existsBooking(row.objectId) && repository.existsShipment(row.objectId),
                "Import report did not use generated booking ID");
    }
    require(service.confirmImport("NVDH", true).getStatus() == ImportStatus::Rejected,
            "Repeat confirmation accepted");

    // API BookingShipmentService commit trước audit; không báo thất bại lưu hoặc nhập lại.
    service.previewImport("NVDH", ImportKind::Booking, "bookings");
    logger.setFailNextAppend(true);
    report = service.confirmImport("NVDH", true);
    require(report.getStatus() == ImportStatus::AuditFailed &&
            report.getCounts().importedRows == 1 && repository.getAllBookings().size() == 3 &&
            repository.getAllShipments().size() == 3 &&
            repository.getAllCustomerOperations().size() == 3,
            "Audit failure after commit misreported or continued import");
    require(report.getRows()[1].status == ImportRowStatus::Valid &&
            repository.existsBooking(report.getRows()[0].objectId),
            "Audit failure lost committed booking ID");
}
}
