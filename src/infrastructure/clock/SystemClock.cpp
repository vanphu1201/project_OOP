#include "infrastructure/clock/SystemClock.h"

#include <chrono>
#include <ctime>
#include <stdexcept>

namespace logistics {

DateTime SystemClock::now() const {
    const auto nowPoint = std::chrono::system_clock::now();
    const std::time_t rawTime = std::chrono::system_clock::to_time_t(nowPoint);

    std::tm localTm{};
#if defined(_WIN32)
    if (localtime_s(&localTm, &rawTime) != 0) {
        throw std::runtime_error("SystemClock failed to convert system time to local time");
    }
#else
    if (localtime_r(&rawTime, &localTm) == nullptr) {
        throw std::runtime_error("SystemClock failed to convert system time to local time");
    }
#endif

    // Tránh lỗi invariant nếu hệ điều hành trả giây nhuận (tm_sec == 60).
    const int safeSecond = (localTm.tm_sec > 59) ? 59 : localTm.tm_sec;

    return DateTime(
        localTm.tm_year + 1900,
        localTm.tm_mon + 1,
        localTm.tm_mday,
        localTm.tm_hour,
        localTm.tm_min,
        safeSecond
    );
}

} // namespace logistics
