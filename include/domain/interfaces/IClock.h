#pragma once

#include "domain/common/DateTime.h"

namespace logistics {

// Interface: IClock (Domain Core)
// Hợp đồng (P1/P2/P3/P5 — D2 C-49, D3 Mục 4.3):
// - Định nghĩa nguồn thời gian thống nhất, có thể thay thế cho toàn bộ nghiệp vụ.
// - Tầng Domain Core chỉ quan sát qua const IClock&, tuyệt đối không truy cập trực tiếp
//   đồng hồ hệ điều hành (<chrono>/<ctime>).
// - Virtual destructor bắt buộc để hủy an toàn qua lớp cơ sở đa hình.
// - Vô hiệu hóa Copy/Move để tránh object slicing và giữ ổn định các tham chiếu const IClock&.
class IClock {
public:
    virtual ~IClock() = default;

    IClock(const IClock&) = delete;
    IClock& operator=(const IClock&) = delete;
    IClock(IClock&&) = delete;
    IClock& operator=(IClock&&) = delete;

    // Trả về thời điểm hiện tại theo nguồn thời gian được cấu hình.
    virtual DateTime now() const = 0;

protected:
    IClock() = default;
};

} // namespace logistics
