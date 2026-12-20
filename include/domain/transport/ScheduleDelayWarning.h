#pragma once

#include <cstdint>
#include <string>

namespace logistics {

enum class DelaySeverity {
    OnTime,
    MinorDelay,
    ModerateDelay,
    SevereDelay
};

struct ScheduleDelayWarning {
    std::string shipmentId;
    std::string containerId;
    std::string shippingRouteId;
    int plannedDurationHours = 0;
    int actualOrElapsedHours = 0;
    std::int64_t delayHours = 0;
    DelaySeverity severity = DelaySeverity::OnTime;
    std::string reason;

    bool isDelayed() const noexcept {
        return delayHours > 0;
    }
};

} // namespace logistics
