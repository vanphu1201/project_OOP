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
class EmptyErrorReader final : public ICsvReader {
public:
    CsvRows read(const std::string&) const override { throw std::runtime_error(""); }
};
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
}

void testImportService() {
    static_assert(!std::is_copy_constructible_v<ImportService>);
    static_assert(!std::is_copy_assignable_v<ImportService>);
    static_assert(!std::is_move_constructible_v<ImportService>);
    static_assert(!std::is_move_assignable_v<ImportService>);

    static_assert(!std::is_copy_constructible_v<ImportPreview>);
    static_assert(!std::is_copy_assignable_v<ImportPreview>);
    static_assert(!std::is_move_constructible_v<ImportPreview>);
    static_assert(!std::is_move_assignable_v<ImportPreview>);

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
    require(preview.getReport().getStatus() == ImportStatus::Preview &&
            preview.getReport().getCounts().validRows == 2 && !repository.existsContainer("C1"),
            "Container preview changed data");
    auto report = service.confirmImport("NVDH", preview, true);
    require(report.getStatus() == ImportStatus::Completed &&
            report.getCounts().importedRows == 2 && report.getCounts().invalidRows == 1 &&
            repository.findContainerById("C1")->isAvailable() &&
            repository.findContainerById("C2")->isOutOfService() &&
            !repository.existsContainer("C3"), "Container import failed");

    reader.addFile("bookings", {{1, {"requestId", "customerId", "shippingLineId",
                                    "routeId", "cutOffTime", "cargoItems"}},
        {2, {"REQ1", "KH1", "L", "R", "2026-12-03 12:00:00", "Rice|100"}},
        {3, {"REQ2", "KH1", "L", "R", "2026-12-04 12:00:00", "Tea|200"}}});
    auto bookingPreview = service.previewImport("NVDH", ImportKind::Booking, "bookings");
    require(bookingPreview.getReport().getCounts().validRows == 2 && repository.getAllBookings().empty(),
            "Booking preview changed data");
    report = service.confirmImport("NVDH", bookingPreview, false);
    require(report.getStatus() == ImportStatus::Cancelled && repository.getAllBookings().empty(),
            "Cancel created booking");

    require(service.confirmImport("NVDH", bookingPreview, true).getStatus() ==
            ImportStatus::Rejected, "Cancelled preview reused");
    auto deniedPreview = service.previewImport("NVCT", ImportKind::Booking, "bookings");
    require(deniedPreview.getReport().getStatus() == ImportStatus::Rejected,
            "Unauthorized preview accepted");
    require(service.confirmImport("NVDH", deniedPreview, true).getStatus() ==
            ImportStatus::Rejected, "Rejected preview accepted");

    auto rollbackPreview = service.previewImport("NVDH", ImportKind::Booking, "bookings");
    repository.setFailOnCommit(true);
    report = service.confirmImport("NVDH", rollbackPreview, true);
    repository.setFailOnCommit(false);
    require(report.getCounts().importedRows == 0 && report.getCounts().invalidRows == 2 &&
            repository.getAllBookings().empty() && repository.getAllShipments().empty() &&
            repository.getAllCustomerOperations().empty(), "Booking rollback failed");

    auto successfulPreview = service.previewImport("NVDH", ImportKind::Booking, "bookings");
    report = service.confirmImport("NVDH", successfulPreview, true);
    require(report.getStatus() == ImportStatus::Completed && report.getCounts().importedRows == 2 &&
            repository.getAllBookings().size() == 2 && repository.getAllShipments().size() == 2 &&
            repository.getAllCustomerOperations().size() == 2, "Booking or CustomerOperation import failed");
    const auto linkedEntries = audit.findByCorrelationId(successfulPreview.getCorrelationId());
    require(linkedEntries.size() >= 5, "Import and Booking audit not under same correlationId");
    for (const auto& row : report.getRows()) {
        require(repository.existsBooking(row.objectId) && repository.existsShipment(row.objectId),
                "Import report did not use generated booking ID");
    }
    require(service.confirmImport("NVDH", successfulPreview, true).getStatus() == ImportStatus::Rejected,
            "Repeat confirmation accepted");

    // API BookingShipmentService commit trước audit; không báo thất bại lưu hoặc nhập lại.
    auto auditPreview = service.previewImport("NVDH", ImportKind::Booking, "bookings");
    logger.setFailNextAppend(true);
    report = service.confirmImport("NVDH", auditPreview, true);
    require(report.getStatus() == ImportStatus::AuditFailed &&
            report.getCounts().importedRows == 1 && repository.getAllBookings().size() == 3 &&
            repository.getAllShipments().size() == 3 &&
            repository.getAllCustomerOperations().size() == 3,
            "Audit failure after commit misreported or continued import");
    require(report.getRows()[1].status == ImportRowStatus::Valid &&
            repository.existsBooking(report.getRows()[0].objectId),
            "Audit failure lost committed booking ID");
    require(service.confirmImport("NVDH", auditPreview, true).getStatus() ==
            ImportStatus::Rejected && repository.getAllBookings().size() == 3,
            "Preview reused after audit failure");

    // Hai lượt kiểm tra độc lập không ghi đè nhau.
    reader.addFile("fileA", {{1, {"containerId", "status"}}, {2, {"A1", "Available"}}});
    reader.addFile("fileB", {{1, {"containerId", "status"}}, {2, {"B1", "Available"}}});
    auto previewA = service.previewImport("NVDH", ImportKind::Container, "fileA");
    auto previewB = service.previewImport("NVDH", ImportKind::Container, "fileB");
    require(previewA.getCorrelationId() != previewB.getCorrelationId(), "Correlation ID reused");
    require(previewA.getReport().getRows()[0].objectId == "A1" &&
            previewB.getReport().getRows()[0].objectId == "B1",
            "Independent previews contain wrong data");
    report = service.confirmImport("NVDH", previewA, true);
    require(report.getCounts().importedRows == 1 && repository.existsContainer("A1") &&
            !repository.existsContainer("B1"), "Wrong preview confirmed");
    require(service.confirmImport("NVDH", previewA, true).getStatus() ==
            ImportStatus::Rejected, "Consumed preview accepted again");
    report = service.confirmImport("NVDH", previewB, true);
    require(report.getCounts().importedRows == 1 && repository.existsContainer("B1"),
            "Second preview overwritten");

    // Lỗi preview khác hoặc sai quyền không làm mất lượt kiểm tra hợp lệ.
    reader.addFile("fileC", {{1, {"containerId", "status"}}, {2, {"C4", "Available"}}});
    auto previewC = service.previewImport("NVDH", ImportKind::Container, "fileC");
    auto missingPreview = service.previewImport("NVDH", ImportKind::Container, "missing");
    require(missingPreview.getReport().getStatus() == ImportStatus::Rejected,
            "Missing file accepted");
    require(service.confirmImport("NVDH", missingPreview, true).getStatus() ==
            ImportStatus::Rejected, "Missing file preview confirmed");
    require(service.confirmImport("NVCT", previewC, true).getStatus() ==
            ImportStatus::Rejected && !repository.existsContainer("C4"),
            "Unauthorized confirmation accepted");
    require(service.confirmImport("   ", previewC, true).getStatus() ==
            ImportStatus::Rejected && !repository.existsContainer("C4"),
            "Blank role confirmation accepted");
    report = service.confirmImport("NVDH", previewC, true);
    require(report.getCounts().importedRows == 1 && repository.existsContainer("C4"),
            "Valid preview was lost");

    // Dữ liệu thay đổi sau preview phải được kiểm tra lại khi xác nhận (EC4).
    reader.addFile("fileD", {{1, {"containerId", "status"}}, {2, {"D1", "Available"}}});
    auto stalePreview = service.previewImport("NVDH", ImportKind::Container, "fileD");
    containers.registerContainer("D1", true);
    report = service.confirmImport("NVDH", stalePreview, true);
    require(report.getCounts().importedRows == 0 && report.getCounts().invalidRows == 1 &&
            repository.findContainerById("D1")->isOutOfService(),
            "Stale preview overwrote existing data");

    auto timePreview = service.previewImport("NVDH", ImportKind::Booking, "bookings");
    clock.setNow(DateTime(2026, 12, 5));
    report = service.confirmImport("NVDH", timePreview, true);
    require(report.getCounts().invalidRows == 2 && report.getCounts().importedRows == 0 &&
            repository.getAllBookings().size() == 3, "Cutoff recheck failed");

    EmptyErrorReader emptyErrorReader;
    ImportService errorService(emptyErrorReader, validator, containers, bookings, audit);
    const auto errorPreview = errorService.previewImport("NVDH", ImportKind::Container, "error");
    require(errorPreview.getReport().getStatus() == ImportStatus::Rejected &&
            !errorPreview.getReport().getMessage().empty(),
            "Empty exception reason was not normalized");

}
}
