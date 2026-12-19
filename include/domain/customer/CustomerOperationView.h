#pragma once

#include "domain/booking/CargoItem.h"
#include "domain/booking/ShipmentStatus.h"
#include "domain/common/DateTime.h"
#include "domain/customer/CustomerOperationStatus.h"

#include <optional>
#include <string>
#include <vector>

namespace logistics {

// Value Object: CustomerOperationView
// Invariants (C1-9, C1-13, C1-14, C1-15, C1-23, EC1-8, EC1-9):
// - Lưu theo giá trị đủ 6 trường; không giữ con trỏ/tham chiếu tới Entity nguồn.
// - bookingId_ khác rỗng sau trim, không chứa khoảng trắng bên trong.
// - cargoItems_ là bản sao không rỗng.
// - shipmentStatus_ và operationStatus_ thuộc tập đóng hợp lệ.
// - issuedDebitNoteId_ nếu có giá trị phải khác rỗng sau trim và không chứa khoảng trắng bên trong.
// - Nhất quán chéo giữa (operationStatus_, shipmentStatus_, issuedDebitNoteId_):
//   + InProgress <=> issuedDebitNoteId_ rỗng & shipmentStatus_ != Cancelled.
//   + CancelledPendingDebitNote <=> issuedDebitNoteId_ rỗng & shipmentStatus_ == Cancelled.
//   + Completed <=> issuedDebitNoteId_ có giá trị & shipmentStatus_ == Completed.
//   + Cancelled <=> issuedDebitNoteId_ có giá trị & shipmentStatus_ == Cancelled.
// - Bất biến hoàn toàn sau khi khởi tạo; không lộ setter hay tham chiếu ghi.
class CustomerOperationView {
public:
    CustomerOperationView(std::string bookingId,
                          DateTime bookingDate,
                          std::vector<CargoItem> cargoItems,
                          ShipmentStatus shipmentStatus,
                          CustomerOperationStatus operationStatus,
                          std::optional<std::string> issuedDebitNoteId = std::nullopt);

    const std::string& getBookingId() const noexcept;
    const DateTime& getBookingDate() const noexcept;
    const std::vector<CargoItem>& getCargoItems() const noexcept;
    ShipmentStatus getShipmentStatus() const noexcept;
    CustomerOperationStatus getOperationStatus() const noexcept;
    const std::optional<std::string>& getIssuedDebitNoteId() const noexcept;

    // So sánh theo toàn bộ giá trị 6 trường.
    bool operator==(const CustomerOperationView& other) const noexcept;
    bool operator!=(const CustomerOperationView& other) const noexcept;

private:
    std::string bookingId_;
    DateTime bookingDate_;
    std::vector<CargoItem> cargoItems_;
    ShipmentStatus shipmentStatus_;
    CustomerOperationStatus operationStatus_;
    std::optional<std::string> issuedDebitNoteId_;
};

} // namespace logistics
