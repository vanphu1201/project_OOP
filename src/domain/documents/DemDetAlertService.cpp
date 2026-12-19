#include "domain/documents/DemDetAlertService.h"

#include "domain/booking/Booking.h"
#include "domain/booking/Shipment.h"
#include "domain/booking/ShipmentStatus.h"
#include "domain/common/DateTime.h"
#include "domain/common/Role.h"
#include "domain/documents/DemDetAlertItem.h"
#include "domain/documents/DemDetStatus.h"
#include "domain/documents/MissingTariffAlertItem.h"
#include "domain/fees/Tariff.h"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace logistics {

namespace {

struct FeeAlertEvaluation {
    DateTime freeDeadline;
    DemDetStatus status;
    int remainingDays;
    int overdueDays;
};

const Tariff* findApplicableTariff(const IDataRepository& repository,
                                   const std::string& shippingLineId,
                                   const std::string& routeId,
                                   const DateTime& effectiveAt) {
    const Tariff* matched = nullptr;
    for (const Tariff* tariff : repository.getAllTariffs()) {
        if (tariff != nullptr && tariff->appliesTo(shippingLineId, routeId, effectiveAt)) {
            if (matched != nullptr) {
                return nullptr;
            }
            matched = tariff;
        }
    }
    return matched;
}

bool hasCompleteDemDetConfig(const Tariff& tariff, FeeType feeType) {
    return tariff.getFreeDays(feeType).has_value() && !tariff.getTiers(feeType).empty();
}

FeeAlertEvaluation evaluateFeeStatus(const DateTime& arrivedAt,
                                     int freeDays,
                                     const DateTime& scannedAt,
                                     int warningThresholdDays) {
    const DateTime freeDeadline = arrivedAt.addDays(freeDays);
    const std::int64_t diffSeconds = scannedAt.secondsUntil(freeDeadline);

    if (diffSeconds < 0) {
        const std::int64_t excessSeconds = -diffSeconds;
        const std::int64_t overdue =
            (excessSeconds + DateTime::kSecondsPerDay - 1) / DateTime::kSecondsPerDay;
        return FeeAlertEvaluation{
            freeDeadline,
            DemDetStatus::Overdue,
            0,
            static_cast<int>(overdue)
        };
    }

    const std::int64_t remaining = (diffSeconds == 0)
        ? 0
        : (diffSeconds + DateTime::kSecondsPerDay - 1) / DateTime::kSecondsPerDay;
    const DemDetStatus status = (remaining <= static_cast<std::int64_t>(warningThresholdDays))
        ? DemDetStatus::ExpiringSoon
        : DemDetStatus::Safe;

    return FeeAlertEvaluation{
        freeDeadline,
        status,
        static_cast<int>(remaining),
        0
    };
}

} // namespace

DemDetAlertService::DemDetAlertService(const IDataRepository& repository, const IClock& clock)
    : repository_(repository),
      clock_(clock) {}

DemDetAlertReport DemDetAlertService::scanAlerts(const std::string& rawRoleCode,
                                                 int warningThresholdDays) const {
    const DateTime scannedAt = clock_.now();

    const std::optional<Role> parsedRole = parseRole(rawRoleCode);
    if (!parsedRole.has_value()) {
        return DemDetAlertReport::createRejected(scannedAt, "Invalid or missing role code.");
    }
    if (*parsedRole != Role::NVDH) {
        return DemDetAlertReport::createRejected(
            scannedAt, "Only NVDH is authorized to scan DEM/DET alerts.");
    }
    if (warningThresholdDays < 1) {
        return DemDetAlertReport::createRejected(
            scannedAt, "Warning threshold days must be at least 1.");
    }

    int totalArrivedShipments = 0;
    std::vector<DemDetAlertItem> alertItems;
    std::vector<MissingTariffAlertItem> missingTariffItems;

    for (const Shipment* shipment : repository_.getAllShipments()) {
        if (shipment == nullptr || shipment->getStatus() != ShipmentStatus::ArrivedAtPort) {
            continue;
        }

        ++totalArrivedShipments;

        const std::optional<DateTime>& arrivedAt = shipment->getArrivedAt();
        const std::optional<std::string>& containerId = shipment->getContainerId();
        const Booking* booking = repository_.findBookingById(shipment->getShipmentId());
        if (!arrivedAt.has_value() || !containerId.has_value() || booking == nullptr) {
            continue;
        }

        const Tariff* tariff = findApplicableTariff(
            repository_,
            shipment->getShippingLineId(),
            shipment->getRouteId(),
            *arrivedAt);

        if (tariff == nullptr) {
            missingTariffItems.emplace_back(
                shipment->getShipmentId(),
                booking->getBookingId(),
                booking->getCustomerId(),
                *containerId,
                shipment->getShippingLineId(),
                shipment->getRouteId(),
                *arrivedAt,
                "Missing or ambiguous applicable tariff for DEM and DET");
            continue;
        }

        const bool hasDem = hasCompleteDemDetConfig(*tariff, FeeType::DEM);
        const bool hasDet = hasCompleteDemDetConfig(*tariff, FeeType::DET);
        if (!hasDem || !hasDet) {
            std::string detail;
            if (!hasDem && !hasDet) {
                detail = "Missing DEM and DET tariff configuration";
            } else if (!hasDem) {
                detail = "Missing DEM tariff configuration";
            } else {
                detail = "Missing DET tariff configuration";
            }

            missingTariffItems.emplace_back(
                shipment->getShipmentId(),
                booking->getBookingId(),
                booking->getCustomerId(),
                *containerId,
                shipment->getShippingLineId(),
                shipment->getRouteId(),
                *arrivedAt,
                std::move(detail));
            continue;
        }

        const FeeAlertEvaluation demEval = evaluateFeeStatus(
            *arrivedAt,
            *tariff->getFreeDays(FeeType::DEM),
            scannedAt,
            warningThresholdDays);
        const FeeAlertEvaluation detEval = evaluateFeeStatus(
            *arrivedAt,
            *tariff->getFreeDays(FeeType::DET),
            scannedAt,
            warningThresholdDays);

        if (demEval.status == DemDetStatus::Safe && detEval.status == DemDetStatus::Safe) {
            continue;
        }

        alertItems.emplace_back(
            shipment->getShipmentId(),
            booking->getBookingId(),
            booking->getCustomerId(),
            *containerId,
            shipment->getShippingLineId(),
            shipment->getRouteId(),
            *arrivedAt,
            demEval.freeDeadline,
            demEval.status,
            demEval.remainingDays,
            demEval.overdueDays,
            detEval.freeDeadline,
            detEval.status,
            detEval.remainingDays,
            detEval.overdueDays);
    }

    std::string message;
    if (totalArrivedShipments == 0) {
        message = "No arrived shipments found.";
    } else if (alertItems.empty() && missingTariffItems.empty()) {
        message = "All arrived shipments are within safe DEM/DET thresholds.";
    } else if (alertItems.empty()) {
        message = "No DEM/DET alerts found; some arrived shipments are missing tariff configuration.";
    } else {
        message = "DEM/DET alert scan completed.";
    }

    return DemDetAlertReport::createSuccess(
        scannedAt,
        warningThresholdDays,
        totalArrivedShipments,
        std::move(alertItems),
        std::move(missingTariffItems),
        std::move(message));
}

} // namespace logistics
