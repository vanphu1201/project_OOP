#pragma once

#include "domain/interfaces/IClock.h"

#include <cstdint>

namespace logistics {

// Infrastructure: SimulatedClock
// Invariants (P1 — D2 C-49, D3 Mục 4.3):
// - currentTime_ luôn là một DateTime hợp lệ.
// - Thời gian chỉ được phép tiến tới (đơn điệu không giảm).
// - Mọi yêu cầu lùi thời gian (delta < 0 hoặc targetTime < currentTime_) hoặc vượt mốc
//   tối đa 9999-12-31 23:59:59 đều bị từ chối bằng std::invalid_argument và giữ nguyên
//   currentTime_ cũ (strong exception safety).
// - Dùng riêng cho chế độ mô phỏng/demo với bộ dữ liệu tách biệt.
class SimulatedClock final : public IClock {
public:
    explicit SimulatedClock(const DateTime& initialTime);

    DateTime now() const override;

    void advanceSeconds(std::int64_t seconds);
    void advanceMinutes(std::int64_t minutes);
    void advanceHours(std::int64_t hours);
    void advanceDays(std::int64_t days);
    void advanceTo(const DateTime& targetTime);

private:
    DateTime currentTime_;
};

} // namespace logistics
