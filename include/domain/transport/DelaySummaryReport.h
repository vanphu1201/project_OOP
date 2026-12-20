#pragma once

#include "domain/transport/ScheduleDelayWarning.h"

#include <cstddef>
#include <vector>

namespace logistics {

struct DelaySummaryReport {
    std::size_t totalMonitored = 0;
    std::size_t onTimeCount = 0;
    std::size_t delayedCount = 0;
    std::size_t minorDelayCount = 0;
    std::size_t moderateDelayCount = 0;
    std::size_t severeDelayCount = 0;
    int maxDelayHours = 0;
    double averageDelayHoursAmongDelayed = 0.0;
    std::vector<ScheduleDelayWarning> warnings;
};

} // namespace logistics