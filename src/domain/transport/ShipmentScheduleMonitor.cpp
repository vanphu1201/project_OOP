#include "domain/transport/ShipmentScheduleMonitor.h"

#include "domain/booking/Shipment.h"

#include <cstdint>
#include <limits>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace logistics {

ShipmentScheduleMonitor::ShipmentScheduleMonitor(int minorThresholdHours,
                                                 int moderateThresholdHours)
    : minorThresholdHours_(minorThresholdHours),
      moderateThresholdHours_(moderateThresholdHours) {
    if (minorThresholdHours_ <= 0 || moderateThresholdHours_ < minorThresholdHours_) {
        throw std::invalid_argument("Cau hinh nguong canh bao cham lich khong hop le");
    }
}

ScheduleDelayWarning ShipmentScheduleMonitor::evaluate(
    const ShipmentScheduleSnapshot& snapshot) const {
    if (snapshot.plannedDurationHours <= 0) {
        throw std::invalid_argument("Thoi gian du kien (plannedDurationHours) phai lon hon 0");
    }
    if (snapshot.actualOrElapsedHours < 0) {
        throw std::invalid_argument(
            "Thoi gian thuc te/da troi qua (actualOrElapsedHours) khong duoc am");
    }

    ScheduleDelayWarning warning;
    warning.shipmentId = snapshot.shipmentId;
    warning.containerId = snapshot.containerId;
    warning.shippingRouteId = snapshot.shippingRouteId;
    warning.plannedDurationHours = snapshot.plannedDurationHours;
    warning.actualOrElapsedHours = snapshot.actualOrElapsedHours;
    warning.delayHours =
        static_cast<std::int64_t>(snapshot.actualOrElapsedHours) -
        static_cast<std::int64_t>(snapshot.plannedDurationHours);
    warning.reason = snapshot.reason;

    const auto minorThreshold = static_cast<std::int64_t>(minorThresholdHours_);
    const auto moderateThreshold = static_cast<std::int64_t>(moderateThresholdHours_);

    if (warning.delayHours <= 0) {
        warning.severity = DelaySeverity::OnTime;
    } else if (warning.delayHours <= minorThreshold) {
        warning.severity = DelaySeverity::MinorDelay;
    } else if (warning.delayHours <= moderateThreshold) {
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
            if (w.delayHours > std::numeric_limits<long long>::max() - delayedHoursSum) {
                delayedHoursSum = std::numeric_limits<long long>::max();
            } else {
                delayedHoursSum += w.delayHours;
            }

            if (w.delayHours > static_cast<std::int64_t>(report.maxDelayHours)) {
                using MaxDelayT = std::decay_t<decltype(report.maxDelayHours)>;
                const auto maxLimit =
                    static_cast<std::int64_t>(std::numeric_limits<MaxDelayT>::max());
                report.maxDelayHours =
                    (w.delayHours > maxLimit)
                        ? std::numeric_limits<MaxDelayT>::max()
                        : static_cast<MaxDelayT>(w.delayHours);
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
        const ShipmentStatus status = s->getStatus();
        if (status == ShipmentStatus::Cancelled || status == ShipmentStatus::BookingIssued) {
            continue;
        }

        int plannedHours = defaultPlannedHours;
        const auto it = plannedHoursByRoute.find(s->getRouteId());
        if (it != plannedHoursByRoute.end()) {
            plannedHours = it->second;
        }
        if (plannedHours <= 0) {
            continue;
        }

        ShipmentScheduleSnapshot snap;
        snap.shipmentId = s->getShipmentId();
        snap.shippingRouteId = s->getRouteId();
        snap.containerId = s->getContainerId().value_or("");
        snap.plannedDurationHours = plannedHours;
        snap.actualOrElapsedHours =
            elapsedHoursFn ? elapsedHoursFn(*s, plannedHours) : plannedHours;

        snapshots.push_back(std::move(snap));
    }

    return buildSummary(snapshots);
}

} // namespace logistics
