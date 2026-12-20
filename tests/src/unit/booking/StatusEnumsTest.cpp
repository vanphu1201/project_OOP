#include "domain/booking/BookingStatus.h"
#include "domain/booking/ShipmentStatus.h"
#include "domain/booking/SurchargeType.h"

#include <cstdlib>
#include <iostream>

namespace {

using logistics::BookingStatus;
using logistics::ShipmentStatus;
using logistics::SurchargeType;
using logistics::isTerminalShipmentStatus;
using logistics::isValidBookingStatus;
using logistics::isValidShipmentStatus;
using logistics::isValidSurchargeType;
using logistics::kSurchargeTypes;
using logistics::parseBookingStatus;
using logistics::parseShipmentStatus;
using logistics::parseSurchargeType;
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
    check(parseBookingStatus("Issued") == BookingStatus::Issued, "parse Issued");
    check(parseBookingStatus("Cancelled") == BookingStatus::Cancelled, "parse Cancelled");
    check(!parseBookingStatus("").has_value(), "reject empty BookingStatus");
    check(!parseBookingStatus("   ").has_value(), "reject blank BookingStatus");
    check(!parseBookingStatus("issued").has_value(), "reject wrong case BookingStatus");
    check(!parseBookingStatus(" Issued").has_value(), "reject leading space BookingStatus");
    check(!parseBookingStatus("Issued ").has_value(), "reject trailing space BookingStatus");
    check(!parseBookingStatus("Completed").has_value(), "reject unrelated BookingStatus");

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

    check(parseShipmentStatus("BookingIssued") == ShipmentStatus::BookingIssued, "parse BookingIssued");
    check(parseShipmentStatus("InTransit") == ShipmentStatus::InTransit, "parse InTransit");
    check(parseShipmentStatus("ArrivedAtPort") == ShipmentStatus::ArrivedAtPort, "parse ArrivedAtPort");
    check(parseShipmentStatus("Completed") == ShipmentStatus::Completed, "parse Completed");
    check(parseShipmentStatus("Cancelled") == ShipmentStatus::Cancelled, "parse Cancelled");

    check(!parseShipmentStatus("").has_value(), "reject empty ShipmentStatus");
    check(!parseShipmentStatus("   ").has_value(), "reject blank ShipmentStatus");
    check(!parseShipmentStatus("intransit").has_value(), "reject wrong case ShipmentStatus");
    check(!parseShipmentStatus(" InTransit").has_value(), "reject leading space ShipmentStatus");
    check(!parseShipmentStatus("Completed ").has_value(), "reject trailing space ShipmentStatus");
    check(!parseShipmentStatus("InProgress").has_value(), "reject CustomerOperationStatus value");

    const auto invalidStatus = static_cast<ShipmentStatus>(-5);
    check(!isValidShipmentStatus(invalidStatus), "invalid ShipmentStatus rejected");
    check(!isTerminalShipmentStatus(invalidStatus), "invalid ShipmentStatus non-terminal");
    check(toString(invalidStatus).empty(), "invalid ShipmentStatus toString empty");
}

void testSurchargeType() {
    check(kSurchargeTypes.size() == 3, "SurchargeType closed set has 3 entries");

    check(isValidSurchargeType(SurchargeType::THC), "THC valid");
    check(isValidSurchargeType(SurchargeType::SealFee), "SealFee valid");
    check(isValidSurchargeType(SurchargeType::BillOfLadingFee), "BillOfLadingFee valid");

    check(toString(SurchargeType::THC) == "THC", "THC string");
    check(toString(SurchargeType::SealFee) == "SealFee", "SealFee string");
    check(toString(SurchargeType::BillOfLadingFee) == "BillOfLadingFee", "BillOfLadingFee string");

    check(parseSurchargeType("THC") == SurchargeType::THC, "parse THC");
    check(parseSurchargeType("SealFee") == SurchargeType::SealFee, "parse SealFee");
    check(parseSurchargeType("BillOfLadingFee") == SurchargeType::BillOfLadingFee,
          "parse BillOfLadingFee");

    for (const auto& entry : kSurchargeTypes) {
        check(isValidSurchargeType(entry.type), "SSOT entry valid");
        check(toString(entry.type) == entry.code, "SSOT entry toString matches");
        check(parseSurchargeType(entry.code) == entry.type, "SSOT entry round-trip parse matches");
    }

    // Từ chối chuỗi rỗng, có khoảng trắng, sai hoa thường hoặc giá trị đã loại bỏ khỏi danh mục.
    check(!parseSurchargeType("").has_value(), "reject empty SurchargeType");
    check(!parseSurchargeType("   ").has_value(), "reject blank SurchargeType");
    check(!parseSurchargeType(" THC").has_value(), "reject leading space SurchargeType");
    check(!parseSurchargeType("THC ").has_value(), "reject trailing space SurchargeType");
    check(!parseSurchargeType("thc").has_value(), "reject wrong case SurchargeType");
    check(!parseSurchargeType("Other").has_value(), "reject removed Other");
    check(!parseSurchargeType("Demurrage").has_value(), "reject removed Demurrage");
    check(!parseSurchargeType("Detention").has_value(), "reject removed Detention");
    check(!parseSurchargeType("StorageFee").has_value(), "reject removed StorageFee");

    const auto invalidType = static_cast<SurchargeType>(99);
    check(!isValidSurchargeType(invalidType), "out-of-range SurchargeType(99) rejected");
    check(toString(invalidType).empty(), "out-of-range SurchargeType(99) toString empty");
}

} // namespace

int main() {
    testBookingStatus();
    testShipmentStatus();
    testSurchargeType();

    if (g_failedChecks != 0) {
        std::cerr << "StatusEnumsTest failed with " << g_failedChecks << " error(s).\n";
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
