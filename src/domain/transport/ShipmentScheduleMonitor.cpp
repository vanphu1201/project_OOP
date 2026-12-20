#include "domain/transport/ShipmentScheduleMonitor.h"

#include "domain/booking/Shipment.h"

#include <stdexcept>
#include <utility>

namespace logistics {

ShipmentScheduleMonitor::ShipmentScheduleMonitor(int minorThresholdHours,
                                                 int moderateThresholdHours)
    : minorThresholdHours_(minorThresholdHours),
      moderateThresholdHours_(moderateThresholdHours) {
    if (minorThresholdHours_ <= 0 || moderateThresholdHours_ < minorThresholdHours_) {
        throw std::invalid_argument("Invalid delay threshold configuration");
    }
}

ScheduleDelayWarning ShipmentScheduleMonitor::evaluate(
    const ShipmentScheduleSnapshot& snapshot) const {
    ScheduleDelayWarning warning;
    warning.shipmentId = snapshot.shipmentId;
    warning.containerId = snapshot.containerId;
    warning.shippingRouteId = snapshot.shippingRouteId;
    warning.plannedDurationHours = snapshot.plannedDurationHours;
    warning.actualOrElapsedHours = snapshot.actualOrElapsedHours;
    warning.delayHours = snapshot.actualOrElapsedHours - snapshot.plannedDurationHours;
    warning.reason = snapshot.reason;

    if (warning.delayHours <= 0) {
        warning.severity = DelaySeverity::OnTime;
    } else if (warning.delayHours <= minorThresholdHours_) {
        warning.severity = DelaySeverity::MinorDelay;
    } else if (warning.delayHours <= moderateThresholdHours_) {
        warning.severity = DelaySeverity::ModerateDelay;
    } else {
        warning.severity = DelaySeverity::SevereDelay;
    }

    return warning;
}

DelaySummaryReport ShipmentScheduleMonitor::buildSummary(
    const std::vector<ShipmentScheduleSnapshot>& snapshots) const {
    DelaySummaryReport report;
    report.totalMonitored = snapshots.size();
    report.warnings.reserve(snapshots.size());

    long long delayedHoursSum = 0;

    for (const auto& snap : snapshots) {
        ScheduleDelayWarning w = evaluate(snap);
        if (!w.isDelayed()) {
            ++report.onTimeCount;
        } else {
            ++report.delayedCount;
            delayedHoursSum += w.delayHours;
            if (w.delayHours > report.maxDelayHours) {
                report.maxDelayHours = w.delayHours;
            }
            switch (w.severity) {
                case DelaySeverity::MinorDelay:
                    ++report.minorDelayCount;
                    break;
                case DelaySeverity::ModerateDelay:
                    ++report.moderateDelayCount;
                    break;
                case DelaySeverity::SevereDelay:
                    ++report.severeDelayCount;
                    break;
                case DelaySeverity::OnTime:
                    break;
            }
        }
        report.warnings.push_back(std::move(w));
    }

    if (report.delayedCount > 0) {
        report.averageDelayHoursAmongDelayed =
            static_cast<double>(delayedHoursSum) / static_cast<double>(report.delayedCount);
    }

    return report;
}

DelaySummaryReport ShipmentScheduleMonitor::monitorFromRepository(
    const IDataRepository& repository,
    const std::unordered_map<std::string, int>& plannedHoursByRoute,
    const std::function<int(const Shipment&, int plannedHours)>& elapsedHoursFn,
    int defaultPlannedHours) const {
    std::vector<ShipmentScheduleSnapshot> snapshots;
    const auto shipments = repository.getAllShipments();
    snapshots.reserve(shipments.size());

    for (const Shipment* s : shipments) {
        if (s == nullptr) {
            continue;
        }

        int plannedHours = defaultPlannedHours;
        const auto it = plannedHoursByRoute.find(s->getRouteId());
        if (it != plannedHoursByRoute.end()) {
            plannedHours = it->second;
        }

        ShipmentScheduleSnapshot snap;
        snap.shipmentId = s->getShipmentId();
        snap.shippingRouteId = s->getRouteId();
        snap.containerId = s->getContainerId().value_or("");
        snap.plannedDurationHours = plannedHours;
        snap.actualOrElapsedHours = elapsedHoursFn ? elapsedHoursFn(*s, plannedHours) : plannedHours;

        snapshots.push_back(std::move(snap));
    }

    return buildSummary(snapshots);
}

} // namespace logistics