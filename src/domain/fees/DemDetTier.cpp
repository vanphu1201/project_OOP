#include "domain/fees/DemDetTier.h"
#include <algorithm>
#include <stdexcept>

namespace logistics {
DemDetTier::DemDetTier(int startDay, std::optional<int> endDay, Money dailyRate)
    : startDay_(startDay), endDay_(endDay), dailyRate_(dailyRate) {
    if (startDay <= 0 || (endDay && *endDay < startDay) || dailyRate <= Money(0))
        throw std::invalid_argument("Bac phi khong hop le");
}
int DemDetTier::getStartDay() const noexcept { return startDay_; }
std::optional<int> DemDetTier::getEndDay() const noexcept { return endDay_; }
Money DemDetTier::getDailyRate() const noexcept { return dailyRate_; }
std::int64_t DemDetTier::countDays(std::int64_t overdueDays) const {
    if (overdueDays < 0) throw std::invalid_argument("So ngay vuot am");
    if (overdueDays < startDay_) return 0;
    const auto last = endDay_ ? std::min(overdueDays, std::int64_t(*endDay_)) : overdueDays;
    return last - startDay_ + 1;
}
Money DemDetTier::calculateFee(std::int64_t overdueDays) const {
    return dailyRate_ * countDays(overdueDays);
}
}
