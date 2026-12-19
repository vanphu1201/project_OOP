#pragma once

#include "domain/booking/SurchargeType.h"
#include "domain/interfaces/IDataRepository.h"
#include "domain/undo/IUndoableCommand.h"

#include <string>

namespace logistics {

// Concrete Command: RecordSurchargeCommand (NVDH — YCTC5)
// Invariants (P1/P2/P3 — D2 YCTC5, C-24, C-46, D3):
// - Chỉ giữ tham chiếu không sở hữu IDataRepository& và dữ liệu giá trị (shipmentId_, surchargeType_);
//   tuyệt đối không giữ con trỏ/tham chiếu lâu dài tới Shipment để tránh tham chiếu treo.
// - shipmentId_ không được rỗng hoặc chỉ chứa khoảng trắng; surchargeType_ phải hợp lệ.
// - Chỉ hoàn tác khi: Shipment tồn tại, chưa Cancelled, chưa có DebitNote gắn shipmentId_
//   (nháp hoặc đã phát hành), và phụ phí gốc còn tồn tại trên Shipment.
// - Thực hiện theo Tell-don't-ask qua Shipment::removeSurcharge() và IDataRepository::saveShipment().
class RecordSurchargeCommand final : public IUndoableCommand {
public:
    explicit RecordSurchargeCommand(IDataRepository& repository,
                                    std::string shipmentId,
                                    SurchargeType surchargeType);

    Role allowedRole() const noexcept override;
    UndoableOperationType operationType() const noexcept override;
    std::string description() const override;
    UndoResult undo() override;

private:
    IDataRepository& repository_;
    std::string shipmentId_;
    SurchargeType surchargeType_;
};

} // namespace logistics
