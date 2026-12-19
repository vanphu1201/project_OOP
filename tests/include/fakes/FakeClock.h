#pragma once

#include "domain/interfaces/IClock.h"

#include <cstdint>

namespace logistics {

// Test Fake: FakeClock
// Trách nhiệm:
// - Cung cấp nguồn thời gian kiểm soát hoàn toàn cho kiểm thử tự động.
// - Không sử dụng trong vận hành thực tế.
// - Cho phép đặt trực tiếp thời điểm (setNow) hoặc dịch chuyển để test các ca biên
//   (cắt máng, DEM/DET, chậm lịch, Audit Log).
class FakeClock final : public IClock {
public:
    explicit FakeClock(const DateTime& initialTime);

    DateTime now() const override;

    void setNow(const DateTime& newTime);
    void advanceSeconds(std::int64_t seconds);
    void advanceMinutes(std::int64_t minutes);
    void advanceHours(std::int64_t hours);
    void advanceDays(std::int64_t days);

private:
    DateTime currentTime_;
};

} // namespace logistics
