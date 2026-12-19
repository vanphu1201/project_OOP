#include "infrastructure/clock/SimulatedClock.h"

#include <stdexcept>

namespace logistics {

SimulatedClock::SimulatedClock(const DateTime& initialTime)
    : currentTime_(initialTime) {}

DateTime SimulatedClock::now() const {
    return currentTime_;
}

void SimulatedClock::advanceSeconds(std::int64_t seconds) {
    if (seconds < 0) {
        throw std::invalid_argument("SimulatedClock cannot move backward in time (negative seconds)");
    }
    const DateTime next = currentTime_.addSeconds(seconds);
    currentTime_ = next;
}

void SimulatedClock::advanceMinutes(std::int64_t minutes) {
    if (minutes < 0) {
        throw std::invalid_argument("SimulatedClock cannot move backward in time (negative minutes)");
    }
    const DateTime next = currentTime_.addMinutes(minutes);
    currentTime_ = next;
}

void SimulatedClock::advanceHours(std::int64_t hours) {
    if (hours < 0) {
        throw std::invalid_argument("SimulatedClock cannot move backward in time (negative hours)");
    }
    const DateTime next = currentTime_.addHours(hours);
    currentTime_ = next;
}

void SimulatedClock::advanceDays(std::int64_t days) {
    if (days < 0) {
        throw std::invalid_argument("SimulatedClock cannot move backward in time (negative days)");
    }
    const DateTime next = currentTime_.addDays(days);
    currentTime_ = next;
}

void SimulatedClock::advanceTo(const DateTime& targetTime) {
    if (targetTime < currentTime_) {
        throw std::invalid_argument("SimulatedClock cannot move backward to an earlier DateTime");
    }
    currentTime_ = targetTime;
}

} // namespace logistics
