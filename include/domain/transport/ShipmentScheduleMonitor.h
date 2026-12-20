#pragma once

#include "domain/interfaces/IDataRepository.h"
#include "domain/transport/DelaySummaryReport.h"
#include "domain/transport/ScheduleDelayWarning.h"

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace logistics {

struct ShipmentScheduleSnapshot {
    std::string shipmentId;
    std::string containerId;
    std::string shippingRouteId;
    int plannedDurationHours = 0;
    int actualOrElapsedHours = 0;
    std::string reason;
};

class ShipmentScheduleMonitor {
public:
    explicit ShipmentScheduleMonitor(int minorThresholdHours = 6,
                                     int moderateThresholdHours = 24);

    ScheduleDelayWarning evaluate(const ShipmentScheduleSnapshot& snapshot) const;
    DelaySummaryReport buildSummary(const std::vector<ShipmentScheduleSnapshot>& snapshots) const;

    DelaySummaryReport monitorFromRepository(
        const IDataRepository& repository,
        const std::unordered_map<std::string, int>& plannedHoursByRoute,
        const std::function<int(const Shipment&, int plannedHours)>& elapsedHoursFn,
        int defaultPlannedHours = 0) const;

private:
    int minorThresholdHours_;
    int moderateThresholdHours_;
};

} // namespace logistics