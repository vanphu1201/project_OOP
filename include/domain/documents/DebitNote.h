#pragma once

#include "domain/common/DateTime.h"
#include "domain/documents/AdjustmentNote.h"
#include "domain/fees/Money.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace logistics {

// Tập giá trị đóng trạng thái chứng từ DebitNote (C-34, C-39, C-40).
enum class DebitNoteStatus {
    Draft,
    Issued
};

bool isValidDebitNoteStatus(DebitNoteStatus status) noexcept;
std::string debitNoteStatusToString(DebitNoteStatus status);
std::string debitNoteStatusToDisplayLabel(DebitNoteStatus status);
std::optional<DebitNoteStatus> parseDebitNoteStatus(std::string_view code);

// Value Object: DebitNoteFeeItem (khoản phí cấu thành trên DebitNote).
// Hỗ trợ cấu trúc khoản phí linh hoạt theo MC3 (Lô hàng Hoàn tất: giá trị hàng hóa,
// cước vận chuyển, phụ phí, phí DEM, phí DET...; Lô hàng Đã hủy: phí hủy Booking,
// phụ phí phát sinh trước khi hủy).
class DebitNoteFeeItem {
public:
    explicit DebitNoteFeeItem(std::string feeItemId,
                              std::string label,
                              Money amount);

    const std::string& feeItemId() const noexcept;
    const std::string& label() const noexcept;
    Money amount() const noexcept;

    bool operator==(const DebitNoteFeeItem& other) const noexcept;
    bool operator!=(const DebitNoteFeeItem& other) const noexcept;

private:
    std::string feeItemId_;
    std::string label_;
    Money amount_;
};

// Entity: DebitNote (Tác giả: Lâm Thanh Trúc)
// Invariants (D2 C-31 đến C-40, EC-11 đến EC-14, MC3, YCTC5; D3 P1, P3):
// - Là Entity có định danh nghiệp vụ duy nhất (debitNoteId); so sánh bằng (==, !=)
//   theo debitNoteId. Vô hiệu hóa Copy (= delete), cho phép Move (= default).
// - debitNoteId và shipmentId khác rỗng sau khi loại khoảng trắng đầu/cuối;
//   chỉ lưu shipmentId theo giá trị (không giữ con trỏ sở hữu tới Shipment).
// - Danh sách khoản phí gốc (feeItems) khác rỗng, không trùng feeItemId, và tổng tiền
//   ban đầu luôn là số nguyên dương lớn hơn 0 (C-32).
// - Trạng thái chỉ thuộc {Draft, Issued}. Bản Draft sở hữu độc quyền danh sách
//   AdjustmentNote (Composition qua std::vector<AdjustmentNote>).
// - Quy tắc C-36: trên cùng một khoản phí chỉ áp dụng AdjustmentNote mới nhất
//   (không cộng dồn phiếu cũ), các khoản phí khác nhau xử lý độc lập, khoản không có
//   phiếu giữ nguyên giá trị gốc.
// - Quy tắc C-37, C-39, C-40: createIssuedSnapshot() tạo một đối tượng DebitNote mới
//   ở trạng thái Issued (chỉ khi là Draft và tổng sau điều chỉnh > 0), sao chép theo
//   giá trị các khoản phí gốc cùng các AdjustmentNote có hiệu lực, bảo toàn sourceDraftId.
//   Bản Issued bất biến tuyệt đối (chặn addAdjustment, removeAdjustment, createIssuedSnapshot).
// - Quy tắc YCTC5: canRevokeDraft() chỉ trả về true khi là Draft và không còn
//   AdjustmentNote phụ thuộc (LIFO).
class DebitNote {
public:
    // Khởi tạo bản nháp (Draft) với danh sách AdjustmentNote rỗng.
    explicit DebitNote(std::string debitNoteId,
                       std::string shipmentId,
                       DateTime createdAt,
                       std::vector<DebitNoteFeeItem> feeItems);

    DebitNote(const DebitNote&) = delete;
    DebitNote& operator=(const DebitNote&) = delete;
    DebitNote(DebitNote&&) noexcept = default;
    DebitNote& operator=(DebitNote&&) noexcept = default;
    ~DebitNote() = default;

    const std::string& debitNoteId() const noexcept;
    const std::string& shipmentId() const noexcept;
    DebitNoteStatus status() const noexcept;
    bool isDraft() const noexcept;
    bool isIssued() const noexcept;
    const DateTime& createdAt() const noexcept;
    const std::optional<DateTime>& issuedAt() const noexcept;
    const std::optional<std::string>& sourceDraftId() const noexcept;

    const std::vector<DebitNoteFeeItem>& feeItems() const noexcept;
    const std::vector<AdjustmentNote>& adjustments() const noexcept;

    const DebitNoteFeeItem* findFeeItem(std::string_view feeItemId) const noexcept;
    bool hasFeeItem(std::string_view feeItemId) const noexcept;
    bool hasAdjustment(std::string_view adjustmentId) const noexcept;

    // Tổng tiền ban đầu từ các khoản phí gốc (luôn > Money(0)).
    Money calculateInitialTotal() const;

    // Danh sách các phiếu điều chỉnh đang thực sự có hiệu lực theo quy tắc C-36
    // (mỗi khoản phí tối đa một phiếu mới nhất, giữ thứ tự theo feeItems).
    std::vector<AdjustmentNote> effectiveAdjustments() const;

    // Danh sách khoản phí sau khi áp dụng các phiếu điều chỉnh có hiệu lực.
    std::vector<DebitNoteFeeItem> calculateAdjustedFeeItems() const;

    // Tổng tiền sau khi áp dụng các phiếu điều chỉnh có hiệu lực (C-36, C-37).
    Money calculateAdjustedTotal() const;

    // Tiếp nhận một AdjustmentNote hợp lệ vào bản nháp (C-34, C-35, C-40).
    // Đảm bảo strong exception guarantee: nếu từ chối thì bản nháp không đổi.
    void addAdjustment(const AdjustmentNote& adjustment);

    // Thu hồi đúng một AdjustmentNote trên bản nháp theo adjustmentId (YCTC5, C-40)
    // và trả về bản sao của phiếu đã gỡ để phục vụ ghi nhận AuditLog / UndoResult.
    AdjustmentNote removeAdjustment(std::string_view adjustmentId);

    // Kiểm tra điều kiện thu hồi bản nháp (YCTC5): phải là Draft và không còn
    // AdjustmentNote phụ thuộc.
    bool canRevokeDraft() const noexcept;

    // Lập bản chụp phát hành mới ở trạng thái Issued (C-37, C-39, C-40).
    // Không làm biến đổi bản nháp hiện tại (bảo toàn bản nháp nếu giao dịch sau đó rollback).
    DebitNote createIssuedSnapshot(std::string issuedDebitNoteId,
                                   DateTime issuedAt) const;

    bool operator==(const DebitNote& other) const noexcept;
    bool operator!=(const DebitNote& other) const noexcept;

private:
    std::string debitNoteId_;
    std::string shipmentId_;
    DebitNoteStatus status_;
    DateTime createdAt_;
    std::optional<DateTime> issuedAt_;
    std::optional<std::string> sourceDraftId_;
    std::vector<DebitNoteFeeItem> feeItems_;
    std::vector<AdjustmentNote> adjustments_;

    // Constructor nội bộ dùng riêng cho createIssuedSnapshot().
    explicit DebitNote(std::string issuedDebitNoteId,
                       std::string shipmentId,
                       DateTime createdAt,
                       DateTime issuedAt,
                       std::string sourceDraftId,
                       std::vector<DebitNoteFeeItem> feeItems,
                       std::vector<AdjustmentNote> effectiveAdjustments);

    static const AdjustmentNote* findLatestAdjustmentForFee(
        const std::vector<AdjustmentNote>& adjustments,
        std::string_view feeItemId) noexcept;

    static Money applyAdjustmentToFee(Money originalAmount,
                                      std::int64_t adjustmentAmount);
};

} // namespace logistics
