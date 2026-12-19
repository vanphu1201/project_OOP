#pragma once

#include "domain/common/DateTime.h"
#include "domain/fees/Money.h"

#include <cstdint>
#include <string>

namespace logistics {

// Entity: AdjustmentNote (Tác giả: Lâm Thanh Trúc)
// Invariants (D2 C-34, C-35, C-49, EC-8, EC-12; D3 P1, P3):
// - Là Entity có định danh riêng (adjustmentId), bất biến hoàn toàn sau khởi tạo;
//   so sánh bằng (==, !=) theo adjustmentId.
// - Các trường adjustmentId, debitNoteId, feeItemId và reason sau khi loại bỏ
//   khoảng trắng ASCII đầu/cuối đều khác rỗng.
// - adjustmentAmount là số nguyên có dấu khác 0 (tách biệt kiểu với Money không âm):
//   + Nếu âm: trị tuyệt đối không vượt quá giá trị gốc của khoản phí tham chiếu
//     (adjustmentAmount >= -originalFeeAmount.getValue()).
//   + Nếu dương: không gây tràn số int64_t khi cộng vào originalFeeAmount.
// - createdAt là thời điểm lập hợp lệ từ IClock.
// - Tuân thủ Rule of Zero thuần (cho phép Copy/Move mặc định để lưu trong
//   std::vector<AdjustmentNote> thuộc quyền sở hữu độc quyền của bản nháp DebitNote).
class AdjustmentNote {
public:
    explicit AdjustmentNote(std::string adjustmentId,
                            std::string debitNoteId,
                            std::string feeItemId,
                            std::int64_t adjustmentAmount,
                            Money originalFeeAmount,
                            std::string reason,
                            DateTime createdAt);

    const std::string& adjustmentId() const noexcept;
    const std::string& debitNoteId() const noexcept;
    const std::string& feeItemId() const noexcept;
    std::int64_t adjustmentAmount() const noexcept;
    const std::string& reason() const noexcept;
    const DateTime& createdAt() const noexcept;

    bool operator==(const AdjustmentNote& other) const noexcept;
    bool operator!=(const AdjustmentNote& other) const noexcept;

private:
    std::string adjustmentId_;
    std::string debitNoteId_;
    std::string feeItemId_;
    std::int64_t adjustmentAmount_;
    std::string reason_;
    DateTime createdAt_;
};

} // namespace logistics
