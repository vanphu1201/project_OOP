#include "domain/transport/ShipmentScheduleMonitor.h"

#include <cassert>
#include <vector>

namespace {

using namespace logistics;

void testBoundarySeverities() {
    ShipmentScheduleMonitor monitor(6, 24);

    assert(monitor.evaluate({"S1", "C1", "R1", 48, 48, ""}).severity == DelaySeverity::OnTime);
    assert(monitor.evaluate({"S2", "C2", "R1", 48, 49, ""}).severity == DelaySeverity::MinorDelay);
    assert(monitor.evaluate({"S3", "C3", "R1", 48, 54, ""}).severity == DelaySeverity::MinorDelay);
    assert(monitor.evaluate({"S4", "C4", "R1", 48, 55, ""}).severity == DelaySeverity::ModerateDelay);
    assert(monitor.evaluate({"S5", "C5", "R1", 48, 72, ""}).severity == DelaySeverity::ModerateDelay);
    assert(monitor.evaluate({"S6", "C6", "R1", 48, 73, ""}).severity == DelaySeverity::SevereDelay);

    const std::vector<ShipmentScheduleSnapshot> snaps{
        {"S1", "C1", "R1", 48, 48, ""},
        {"S2", "C2", "R1", 48, 54, ""},
        {"S3", "C3", "R1", 48, 73, ""},
    };
    const DelaySummaryReport report = monitor.buildSummary(snaps);
    assert(report.totalMonitored == 3);
    assert(report.onTimeCount == 1);
    assert(report.delayedCount == 2);
    assert(report.maxDelayHours == 25);
}

} // namespace

int main() {
    testBoundarySeverities();
    return 0;
}