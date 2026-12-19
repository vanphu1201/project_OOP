#include "domain/booking/BookingStatus.h"
#include "domain/booking/ShipmentStatus.h"

#include <cstdlib>
#include <iostream>

namespace {

using logistics::BookingStatus;
using logistics::ShipmentStatus;
using logistics::isTerminalShipmentStatus;
using logistics::isValidBookingStatus;
using logistics::isValidShipmentStatus;
using logistics::toString;

int g_failedChecks = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "[FAIL] " << message << '\n';
        ++g_failedChecks;
    }
}

void testBookingStatus() {
    check(isValidBookingStatus(BookingStatus::Issued), "Issued valid");
    check(isValidBookingStatus(BookingStatus::Cancelled), "Cancelled valid");
    check(toString(BookingStatus::Issued) == "Issued", "Issued string");
    check(toString(BookingStatus::Cancelled) == "Cancelled", "Cancelled string");

    const auto invalidStatus = static_cast<BookingStatus>(42);
    check(!isValidBookingStatus(invalidStatus), "invalid BookingStatus rejected");
    check(toString(invalidStatus).empty(), "invalid BookingStatus toString empty");
}

void testShipmentStatus() {
    check(isValidShipmentStatus(ShipmentStatus::BookingIssued), "BookingIssued valid");
    check(isValidShipmentStatus(ShipmentStatus::InTransit), "InTransit valid");
    check(isValidShipmentStatus(ShipmentStatus::ArrivedAtPort), "ArrivedAtPort valid");
    check(isValidShipmentStatus(ShipmentStatus::Completed), "Completed valid");
    check(isValidShipmentStatus(ShipmentStatus::Cancelled), "Cancelled valid");

    check(!isTerminalShipmentStatus(ShipmentStatus::BookingIssued), "BookingIssued non-terminal");
    check(!isTerminalShipmentStatus(ShipmentStatus::InTransit), "InTransit non-terminal");
    check(!isTerminalShipmentStatus(ShipmentStatus::ArrivedAtPort), "ArrivedAtPort non-terminal");
    check(isTerminalShipmentStatus(ShipmentStatus::Completed), "Completed terminal");
    check(isTerminalShipmentStatus(ShipmentStatus::Cancelled), "Cancelled terminal");

    check(toString(ShipmentStatus::BookingIssued) == "BookingIssued", "BookingIssued string");
    check(toString(ShipmentStatus::InTransit) == "InTransit", "InTransit string");
    check(toString(ShipmentStatus::ArrivedAtPort) == "ArrivedAtPort", "ArrivedAtPort string");
    check(toString(ShipmentStatus::Completed) == "Completed", "Completed string");
    check(toString(ShipmentStatus::Cancelled) == "Cancelled", "Cancelled string");

    const auto invalidStatus = static_cast<ShipmentStatus>(-5);
    check(!isValidShipmentStatus(invalidStatus), "invalid ShipmentStatus rejected");
    check(!isTerminalShipmentStatus(invalidStatus), "invalid ShipmentStatus non-terminal");
    check(toString(invalidStatus).empty(), "invalid ShipmentStatus toString empty");
}

} // namespace

int main() {
    testBookingStatus();
    testShipmentStatus();

    if (g_failedChecks != 0) {
        std::cerr << "StatusEnumsTest failed with " << g_failedChecks << " error(s).\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
