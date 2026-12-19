#include "fakes/FakeClock.h"

namespace logistics {

FakeClock::FakeClock(const DateTime& initialTime)
    : currentTime_(initialTime) {}

DateTime FakeClock::now() const {
    return currentTime_;
}

void FakeClock::setNow(const DateTime& newTime) {
    currentTime_ = newTime;
}

void FakeClock::advanceSeconds(std::int64_t seconds) {
    const DateTime next = currentTime_.addSeconds(seconds);
    currentTime_ = next;
}

void FakeClock::advanceMinutes(std::int64_t minutes) {
    const DateTime next = currentTime_.addMinutes(minutes);
    currentTime_ = next;
}

void FakeClock::advanceHours(std::int64_t hours) {
    const DateTime next = currentTime_.addHours(hours);
    currentTime_ = next;
}

void FakeClock::advanceDays(std::int64_t days) {
    const DateTime next = currentTime_.addDays(days);
    currentTime_ = next;
}

} // namespace logistics
