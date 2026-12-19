#pragma once
#include "domain/fees/Money.h"
#include <optional>

namespace logistics {
// Bậc tính theo ngày vượt hạn, hai đầu đều được tính.
class DemDetTier {
public:
    DemDetTier(int startDay, std::optional<int> endDay, Money dailyRate);
    int getStartDay() const noexcept;
    std::optional<int> getEndDay() const noexcept;
    Money getDailyRate() const noexcept;
    std::int64_t countDays(std::int64_t overdueDays) const;
    Money calculateFee(std::int64_t overdueDays) const;
private:
    int startDay_;
    std::optional<int> endDay_;
    Money dailyRate_;
};
}
