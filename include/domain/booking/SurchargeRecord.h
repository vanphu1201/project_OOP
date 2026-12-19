#pragma once

#include "domain/booking/SurchargeType.h"
#include "domain/common/DateTime.h"
#include "domain/fees/Money.h"

#include <optional>
#include <string>

namespace logistics {

// Value Object: SurchargeRecord
// Invariants (C-04, C-24, C-49, EC-8):
// - surchargeType_ phải thuộc danh mục đóng hợp lệ (isValidSurchargeType).
// - amount_ > Money(0) (số nguyên dương, từ chối 0 và số âm).
// - recordedAt_ là DateTime hợp lệ (được bảo đảm bởi bất biến của DateTime).
// - description_ tùy chọn: nếu có giá trị thì đã trim khoảng trắng ASCII đầu/cuối;
//   nếu sau trim là chuỗi rỗng thì chuẩn hóa thành std::nullopt.
// - Bất biến hoàn toàn sau khi khởi tạo; không lộ setter hay tham chiếu ghi.
class SurchargeRecord {
public:
    SurchargeRecord(SurchargeType surchargeType,
                    Money amount,
                    DateTime recordedAt,
                    std::optional<std::string> description = std::nullopt);

    SurchargeType getSurchargeType() const noexcept;
    const Money& getAmount() const noexcept;
    const DateTime& getRecordedAt() const noexcept;
    const std::optional<std::string>& getDescription() const noexcept;

    // So sánh theo toàn bộ giá trị 4 trường.
    bool operator==(const SurchargeRecord& other) const noexcept;
    bool operator!=(const SurchargeRecord& other) const noexcept;

private:
    SurchargeType surchargeType_;
    Money amount_;
    DateTime recordedAt_;
    std::optional<std::string> description_;
};

} // namespace logistics
