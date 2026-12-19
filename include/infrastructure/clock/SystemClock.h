#pragma once

#include "domain/interfaces/IClock.h"

namespace logistics {

// Infrastructure: SystemClock
// Trách nhiệm:
// - Đọc thời gian thực từ đồng hồ hệ điều hành (std::chrono::system_clock)
//   và chuyển đổi sang DateTime theo giờ địa phương.
// - Chỉ dùng khi vận hành thực tế; main() tạo, sở hữu và tiêm qua const IClock&.
class SystemClock final : public IClock {
public:
    SystemClock() = default;

    DateTime now() const override;
};

} // namespace logistics
