// Composition Root của hệ thống Logistics FCL.
// Nơi duy nhất khởi tạo các đối tượng tầng Infrastructure, Domain Core và Presentation,
// sau đó tiêm phụ thuộc qua constructor theo kiến trúc 3 tầng.

#include "domain/audit/AuditLog.h"
#include "domain/booking/Booking.h"
#include "domain/booking/BookingShipmentService.h"
#include "domain/booking/Shipment.h"
#include "domain/common/DateTime.h"
#include "domain/customer/Customer.h"
#include "domain/customer/CustomerOperation.h"
#include "domain/customer/CustomerOperationQueryService.h"
#include "domain/customer/CustomerOperationService.h"
#include "domain/customer/CustomerProfileService.h"
#include "domain/documents/DebitNote.h"
#include "domain/documents/DebitNoteService.h"
#include "domain/documents/DemDetAlertService.h"
#include "domain/fees/DemDetFeeCalculator.h"
#include "domain/fees/FreightFeeCalculator.h"
#include "domain/fees/Tariff.h"
#include "domain/fees/TariffQueryService.h"
#include "domain/import/ImportService.h"
#include "domain/import/ImportValidator.h"
#include "domain/interfaces/IClock.h"
#include "domain/transport/Container.h"
#include "domain/transport/ContainerService.h"
#include "domain/transport/ShipmentScheduleMonitor.h"
#include "domain/transport/ShippingLine.h"
#include "domain/transport/ShippingRoute.h"
#include "domain/undo/UndoService.h"
#include "infrastructure/clock/SimulatedClock.h"
#include "infrastructure/clock/SystemClock.h"
#include "infrastructure/csv/CSVReader.h"
#include "infrastructure/logging/FileAuditLogger.h"
#include "infrastructure/persistence/codecs/FileDataRepository.h"
#include "presentation/booking/BookingMenu.h"
#include "presentation/customer/CustomerMenu.h"
#include "presentation/documents/DocumentsMenu.h"
#include "presentation/fees/TariffMenu.h"
#include "presentation/import/ImportMenu.h"
#include "presentation/transport/TransportMenu.h"
#include "presentation/undo/UndoAuditMenu.h"

#include <exception>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>

namespace {

std::string trimCopy(const std::string& s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    const auto last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}

bool readLine(std::istream& input, std::string& out) {
    if (!std::getline(input, out)) {
        return false;
    }
    if (!out.empty() && out.back() == '\r') {
        out.pop_back();
    }
    return true;
}

} // namespace

int main() {
    using namespace logistics;

    try {
        std::filesystem::path dataDir;
        std::unique_ptr<IClock> ownedClock;
        SimulatedClock* simulatedClockPtr = nullptr;

        while (true) {
            std::cout << "=== HE THONG QUAN LY LOGISTICS FCL ===\n"
                      << "Chon che do khoi dong:\n"
                      << "1. Che do Thuc thi (SystemClock, data/runtime)\n"
                      << "2. Che do Demo / Mo phong (SimulatedClock, data/demo)\n"
                      << "0. Thoat\n"
                      << "Chon: ";

            std::string rawMode;
            if (!readLine(std::cin, rawMode)) {
                return 0;
            }
            const std::string modeChoice = trimCopy(rawMode);
            if (modeChoice == "0") {
                return 0;
            }

            if (modeChoice == "1") {
                dataDir = "data/runtime";
                ownedClock = std::make_unique<SystemClock>();
                break;
            }

            if (modeChoice == "2") {
                dataDir = "data/demo";
                const DateTime defaultStart(2026, 12, 20, 8, 0, 0);
                while (true) {
                    std::cout << "Nhap moc thoi gian khoi dau (Enter de dung mac dinh "
                              << defaultStart.toString() << "): ";
                    std::string rawStart;
                    if (!readLine(std::cin, rawStart)) {
                        return 0;
                    }
                    const std::string trimmedStart = trimCopy(rawStart);
                    try {
                        const DateTime initialTime =
                            trimmedStart.empty() ? defaultStart : DateTime::parse(trimmedStart);
                        auto simClock = std::make_unique<SimulatedClock>(initialTime);
                        simulatedClockPtr = simClock.get();
                        ownedClock = std::move(simClock);
                        break;
                    } catch (const std::exception& ex) {
                        std::cout << "Dinh dang thoi gian khong hop le (" << ex.what()
                                  << "). Vui long thu lai.\n";
                    }
                }
                break;
            }

            std::cout << "Lua chon khong hop le. Vui long nhap 0, 1 hoac 2.\n\n";
        }

        std::filesystem::create_directories(dataDir);
        const std::filesystem::path auditFilePath = dataDir / "audit.log";

        // 1. Tầng Infrastructure
        FileDataRepository repository(dataDir);
        try {
            repository.loadAll();
        } catch (const std::exception& ex) {
            std::cerr << "Canh bao khi nap du lieu tu " << dataDir.string() << ": "
                      << ex.what() << '\n';
        }
        FileAuditLogger auditLogger(auditFilePath.string());
        CSVReader csvReader;

        // 2. Tầng Domain Core (tiêm phụ thuộc qua constructor)
        AuditLog auditLog(*ownedClock, auditLogger);
        UndoService undoService(repository, auditLog);

        CustomerProfileService customerProfileService(repository, auditLog);
        CustomerOperationService customerOperationService(repository, auditLog);
        CustomerOperationQueryService customerOperationQueryService(repository, auditLog);

        BookingShipmentService bookingShipmentService(
            repository,
            *ownedClock,
            auditLog,
            &customerOperationService,
            &undoService);

        ContainerService containerService(repository, &auditLog);
        ShipmentScheduleMonitor scheduleMonitor;

        FreightFeeCalculator freightCalculator;
        DemDetFeeCalculator demCalculator(FeeType::DEM);
        DemDetFeeCalculator detCalculator(FeeType::DET);
        TariffQueryService tariffQueryService(repository, auditLog);

        DebitNoteService debitNoteService(
            repository,
            *ownedClock,
            auditLog,
            undoService,
            freightCalculator,
            demCalculator,
            detCalculator,
            &customerOperationService);
        DemDetAlertService demDetAlertService(repository, *ownedClock);

        ImportValidator importValidator(repository, *ownedClock);
        ImportService importService(
            csvReader,
            importValidator,
            containerService,
            bookingShipmentService,
            auditLog);

        // 3. Tầng Presentation (chỉ nhận/xuất I/O, không giữ quy tắc nghiệp vụ)
        CustomerMenu customerMenu(customerProfileService, customerOperationQueryService);
        BookingMenu bookingMenu(bookingShipmentService);
        DocumentsMenu documentsMenu(debitNoteService, demDetAlertService);
        TariffMenu tariffMenu;
        ImportMenu importMenu(importService);
        UndoAuditMenu undoAuditMenu(undoService, auditLog, *ownedClock, simulatedClockPtr);

        std::string rawRoleCode = "NVDH";
        const std::string clockMode =
            (simulatedClockPtr != nullptr) ? "Demo (SimulatedClock)" : "Thuc thi (SystemClock)";

        while (true) {
            std::cout << "\n=== MENU CHINH - LOGISTICS FCL ===\n"
                      << "Vai tro hien tai: " << (rawRoleCode.empty() ? "(trong)" : rawRoleCode) << '\n'
                      << "Che do dong ho  : " << clockMode << '\n'
                      << "Thoi gian       : " << ownedClock->now().toString() << '\n'
                      << "Thu muc du lieu : " << dataDir.string() << '\n'
                      << "1. Khach hang (CustomerMenu)\n"
                      << "2. Booking & Shipment (BookingMenu)\n"
                      << "3. Van tai & Container (TransportMenu)\n"
                      << "4. Chung tu & Canh bao DEM/DET (DocumentsMenu)\n"
                      << "5. Xem bieu phi (TariffMenu)\n"
                      << "6. Nhap du lieu CSV (ImportMenu)\n"
                      << "7. Hoan tac, Nhat ky & Dong ho (UndoAuditMenu)\n"
                      << "8. Doi vai tro hien tai (NVDH / NVCT / ma tuy y)\n"
                      << "9. Luu du lieu ngay (persistAll)\n"
                      << "0. Luu du lieu & Thoat\n"
                      << "Chon: ";

            std::string rawChoice;
            if (!readLine(std::cin, rawChoice)) {
                break;
            }
            const std::string choice = trimCopy(rawChoice);
            if (choice == "0") {
                break;
            }

            try {
                if (choice == "1") {
                    customerMenu.run(rawRoleCode, std::cin, std::cout);
                } else if (choice == "2") {
                    bookingMenu.run(rawRoleCode, std::cin, std::cout);
                } else if (choice == "3") {
                    logistics::presentation::transport::runTransportMenu(
                        containerService, scheduleMonitor, rawRoleCode, std::cin, std::cout, &repository, &undoService, &auditLog);
                } else if (choice == "4") {
                    documentsMenu.run(rawRoleCode, std::cin, std::cout);
                } else if (choice == "5") {
                    tariffMenu.run(rawRoleCode, tariffQueryService, std::cout);
                } else if (choice == "6") {
                    importMenu.run(rawRoleCode, std::cin, std::cout);
                } else if (choice == "7") {
                    undoAuditMenu.run(rawRoleCode, std::cin, std::cout);
                } else if (choice == "8") {
                    std::cout << "Nhap ma vai tro (NVDH / NVCT / hoac ma thu nghiem EC3): ";
                    std::string nextRole;
                    if (!readLine(std::cin, nextRole)) {
                        break;
                    }
                    rawRoleCode = nextRole;
                } else if (choice == "9") {
                    repository.persistAll();
                    std::cout << "Da luu du lieu thanh cong vao " << dataDir.string() << ".\n";
                } else {
                    std::cout << "Lua chon khong hop le.\n";
                }
            } catch (const std::exception& ex) {
                std::cerr << "Loi khi thuc thi menu: " << ex.what() << '\n';
            }
        }

        try {
            repository.persistAll();
            std::cout << "Da dong bo du lieu va thoat an toan.\n";
        } catch (const std::exception& ex) {
            std::cerr << "Loi khi luu du lieu luc thoat: " << ex.what() << '\n';
            return 1;
        }
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "Loi khoi dong hoac van hanh: " << ex.what() << '\n';
        return 1;
    }
}
