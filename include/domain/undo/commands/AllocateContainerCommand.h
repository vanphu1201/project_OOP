#pragma once

#include "domain/interfaces/IDataRepository.h"
#include "domain/undo/IUndoableCommand.h"

#include <string>

namespace logistics {

// Concrete Command: AllocateContainerCommand (NVDH — YCTC5)
// Invariants (P1/P2/P3 — D2 YCTC5, C-15, C-17, C-19, C-46, D3):
// - Chỉ giữ tham chiếu không sở hữu IDataRepository& và mã định danh (shipmentId_, containerId_);
//   tuyệt đối không giữ con trỏ/tham chiếu lâu dài tới Shipment hay Container.
// - shipmentId_ và containerId_ không được rỗng hoặc chỉ chứa khoảng trắng.
// - Chỉ hoàn tác nguyên tử khi: cả Shipment và Container đều tồn tại, Shipment đang ở
//   BookingIssued, liên kết hai chiều Shipment <-> Container còn khớp và Container đang InUse.
// - Thực hiện theo Tell-don't-ask qua Shipment::detachContainer() và Container::release().
class AllocateContainerCommand final : public IUndoableCommand {
public:
    explicit AllocateContainerCommand(IDataRepository& repository,
                                      std::string shipmentId,
                                      std::string containerId);

    Role allowedRole() const noexcept override;
    UndoableOperationType operationType() const noexcept override;
    std::string description() const override;
    UndoResult undo() override;

private:
    IDataRepository& repository_;
    std::string shipmentId_;
    std::string containerId_;
};

} // namespace logistics
