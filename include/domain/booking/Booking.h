#pragma once

#include "domain/booking/BookingStatus.h"
#include "domain/booking/CargoItem.h"
#include "domain/common/DateTime.h"
#include "domain/fees/Money.h"

#include <string>
#include <vector>

namespace logistics {

// Thực thể Đặt chỗ vận chuyển (Booking).
// Invariants:
// - bookingId_, customerId_, shippingLineId_, routeId_ khác rỗng/khoảng trắng và bất biến sau khi khởi tạo (C-05, C-07).
// - bookingDate_ bất biến (C-07).
// - cutOffTime_ bất biến và bắt buộc cutOffTime_ > bookingDate_ (C-08, C-49, EC-1).
// - cargoItems_ có ít nhất 1 phần tử và không đổi sau khi tạo (C-06).
// - Trạng thái thuộc {Issued, Cancelled}; khởi tạo là Issued; chỉ chuyển một chiều
//   sang Cancelled qua cancel() (EC-4: gọi lặp lại sẽ từ chối an toàn, giữ nguyên trạng thái).
// - Không lộ setter phá bất biến hoặc tham chiếu không const vào cargoItems_.
// - Rule of Zero: copy/move mặc định theo value semantics.
class Booking {
public:
    Booking(std::string bookingId,
            std::string customerId,
            std::string shippingLineId,
            std::string routeId,
            DateTime bookingDate,
            DateTime cutOffTime,
            std::vector<CargoItem> cargoItems);

    const std::string& getBookingId() const noexcept;
    const std::string& getCustomerId() const noexcept;
    const std::string& getShippingLineId() const noexcept;
    const std::string& getRouteId() const noexcept;
    const DateTime& getBookingDate() const noexcept;
    const DateTime& getCutOffTime() const noexcept;
    const std::vector<CargoItem>& getCargoItems() const noexcept;
    BookingStatus getStatus() const noexcept;

    // Chuyển trạng thái một chiều Issued -> Cancelled (EC-4).
    // Ném std::logic_error nếu Booking đã ở trạng thái Cancelled và giữ nguyên dữ liệu.
    void cancel();

    // Cộng độc lập giá trị tất cả dòng CargoItem kể cả khi trùng tên/giá trị (C-23).
    Money calculateTotalCargoValue() const;

    // So sánh định danh theo bookingId_.
    bool operator==(const Booking& other) const noexcept;
    bool operator!=(const Booking& other) const noexcept;

private:
    std::string bookingId_;
    std::string customerId_;
    std::string shippingLineId_;
    std::string routeId_;
    DateTime bookingDate_;
    DateTime cutOffTime_;
    std::vector<CargoItem> cargoItems_;
    BookingStatus status_;
};

} // namespace logistics
