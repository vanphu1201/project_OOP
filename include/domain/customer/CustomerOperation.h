#pragma once

#include "domain/customer/CustomerOperationStatus.h"

#include <optional>
#include <string>

namespace logistics {

// Thực thể Theo dõi hoạt động khách hàng theo từng Booking (CustomerOperation).
// Invariants:
// - customerId_ và bookingId_ khác rỗng/khoảng trắng và bất biến sau khi tạo (C1-0, C1-10).
// - Không sao chép trạng thái của Shipment (C1-13).
// - Khởi tạo luôn ở trạng thái InProgress với issuedDebitNoteId_ = std::nullopt.
// - Ràng buộc cặp (status_, issuedDebitNoteId_):
//   + InProgress hoặc CancelledPendingDebitNote <=> issuedDebitNoteId_ rỗng.
//   + Completed hoặc Cancelled <=> issuedDebitNoteId_ khác rỗng (C1-15..C1-17).
// - Chỉ cho phép đúng 3 phép chuyển trạng thái (C1-14) và bất biến hoàn toàn sau khi
//   đạt trạng thái kết thúc (Completed / Cancelled) (C1-17).
// - Rule of Zero: copy/move mặc định theo value semantics.
class CustomerOperation {
public:
    CustomerOperation(std::string customerId, std::string bookingId);

    const std::string& getCustomerId() const noexcept;
    const std::string& getBookingId() const noexcept;
    CustomerOperationStatus getStatus() const noexcept;
    const std::optional<std::string>& getIssuedDebitNoteId() const noexcept;
    bool isTerminal() const noexcept;

    // Chuyển InProgress -> CancelledPendingDebitNote (chỉ hợp lệ từ InProgress).
    void markCancelledPendingDebitNote();

    // Chuyển InProgress -> Completed kèm mã DebitNote đã phát hành khác rỗng.
    void markCompleted(std::string debitNoteId);

    // Chuyển CancelledPendingDebitNote -> Cancelled kèm mã DebitNote đã phát hành khác rỗng.
    void markCancelled(std::string debitNoteId);

    // So sánh định danh theo bookingId.
    bool operator==(const CustomerOperation& other) const noexcept;
    bool operator!=(const CustomerOperation& other) const noexcept;

private:
    std::string customerId_;
    std::string bookingId_;
    CustomerOperationStatus status_;
    std::optional<std::string> issuedDebitNoteId_;
};

} // namespace logistics
