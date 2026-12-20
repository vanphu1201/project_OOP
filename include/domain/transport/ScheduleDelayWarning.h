#pragma once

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
    int delayHours = 0;
    DelaySeverity severity = DelaySeverity::OnTime;
    std::string reason;

    bool isDelayed() const noexcept {
        return delayHours > 0;
    }
};

} // namespace logistics