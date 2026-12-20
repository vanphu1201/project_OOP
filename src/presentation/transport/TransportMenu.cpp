#include "presentation/transport/TransportMenu.h"

#include "domain/audit/AuditLog.h"
#include "domain/documents/DebitNote.h"
#include "domain/interfaces/IDataRepository.h"
#include "domain/undo/AllocateContainerCommand.h"
#include "domain/undo/UndoService.h"

#include <cstddef>
#include <exception>
#include <memory>
#include <string>
#include <vector>

// ... (giữ nguyên toàn bộ namespace {} từ dòng 9 đến dòng 84) ...

void runTransportMenu(ContainerService& containerService,
                      const ShipmentScheduleMonitor& monitor,
                      const std::string& rawRoleCode,
                      std::istream& in,
                      std::ostream& out,
                      IDataRepository* repository,
                      UndoService* undoService,
                      AuditLog* auditLog) {
    // ... (giữ nguyên từ đầu hàm đến nhánh choice == "3") ...

            } else if (choice == "4") {
                std::string cId, rId, sId;
                out << "Ma container: ";
                if (!readLine(in, cId)) {
                    break;
                }
                out << "Ma tuyen: ";
                if (!readLine(in, rId)) {
                    break;
                }
                out << "Ma lo hang (shipment): ";
                if (!readLine(in, sId)) {
                    break;
                }

                // 1. Chặn phân bổ khi lô hàng đã có DebitNote (khớp luồng BookingMenu)
                if (repository != nullptr) {
                    const std::string cleanShipId = trimAscii(sId);
                    bool hasDebitNote = false;
                    for (const DebitNote* dn : repository->getAllDebitNotes()) {
                        if (dn != nullptr && dn->shipmentId() == cleanShipId) {
                            hasDebitNote = true;
                            break;
                        }
                    }
                    if (hasDebitNote) {
                        out << "Loi: Lo hang " << cleanShipId
                            << " da co DebitNote, khong the phan bo container.\n";
                        continue;
                    }
                }

                // 2. Thực hiện phân bổ & đăng ký UndoService nếu được truyền vào
                if (undoService != nullptr && repository != nullptr) {
                    auto cmd = std::make_unique<AllocateContainerCommand>(
                        *repository, containerService, cId, rId, sId, rawRoleCode, auditLog);
                    undoService->execute(std::move(cmd));
                } else {
                    containerService.allocateContainer(cId, rId, sId, rawRoleCode);
                }
                out << "Da phan bo.\n";
            }

    // ... (giữ nguyên nhánh choice == "5", choice == "6" và phần còn lại) ...
}
