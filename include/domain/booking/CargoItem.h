#pragma once

#include "domain/fees/Money.h"

#include <string>

namespace logistics {

// Value Object dòng hàng hóa trong Booking (CargoItem).
// Invariants:
// - productName_ sau khi trim khoảng trắng đầu/cuối phải khác rỗng; không yêu cầu
//   duy nhất giữa các dòng (C-06, C-23).
// - amount_ > Money(0) (C-04, C-06).
// - Bất biến hoàn toàn sau khi khởi tạo; không setter.
// - Rule of Zero: copy/move mặc định theo value semantics.
class CargoItem {
public:
    CargoItem(std::string productName, Money amount);

    const std::string& getProductName() const noexcept;
    const Money& getAmount() const noexcept;

    // So sánh theo giá trị (productName_ và amount_).
    bool operator==(const CargoItem& other) const noexcept;
    bool operator!=(const CargoItem& other) const noexcept;

private:
    std::string productName_;
    Money amount_;
};

} // namespace logistics
