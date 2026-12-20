#pragma once
#include "domain/common/DateTime.h"
#include "domain/booking/SurchargeType.h"
#include "domain/fees/DemDetTier.h"
#include <map>
#include <string>
#include <optional>
#include <vector>

namespace logistics {
enum class FeeType { Freight, DEM, DET };
struct CancellationRate {
    std::int64_t minHoursBeforeCutOff;
    Money amount;
};

// Biểu phí chỉ đọc; thiếu cấu hình khác với mức phí 0.
class Tariff {
public:
    Tariff(std::string shippingLineId, std::string routeId,
           DateTime effectiveFrom, DateTime effectiveTo, std::optional<Money> freightRate,
           std::optional<int> freeDemDays, std::optional<int> freeDetDays,
           std::vector<DemDetTier> demTiers, std::vector<DemDetTier> detTiers,
           std::map<SurchargeType, Money> surchargeRates,
           std::vector<CancellationRate> cancellationRates);
    bool appliesTo(const std::string& lineId, const std::string& routeId,
                   DateTime time) const;
    Money lookupFreightRate(const std::string& lineId, const std::string& routeId,
                            DateTime bookingDate) const;
    Money lookupSurcharge(SurchargeType type, const std::string& lineId,
                          const std::string& routeId, DateTime recordedAt) const;
    Money lookupCancellationFee(const std::string& lineId, const std::string& routeId,
                                DateTime cancelledAt, DateTime cutOffTime) const;
    std::optional<Money> getFreightRate() const noexcept;
    const std::map<SurchargeType, Money>& getSurchargeRates() const & noexcept;
    const std::map<SurchargeType, Money>& getSurchargeRates() const && = delete;
    const std::vector<CancellationRate>& getCancellationRates() const & noexcept;
    const std::vector<CancellationRate>& getCancellationRates() const && = delete;
    std::optional<int> getFreeDays(FeeType type) const;
    const std::vector<DemDetTier>& getTiers(FeeType type) const &;
    const std::vector<DemDetTier>& getTiers(FeeType type) const && = delete;
    std::string getShippingLineId() const;
    std::string getRouteId() const;
    DateTime getEffectiveFrom() const noexcept;
    DateTime getEffectiveTo() const noexcept;
private:
    static void validateTiers(const std::vector<DemDetTier>& tiers);
    void requireApplicable(const std::string& lineId, const std::string& routeId,
                           DateTime time) const;
    std::string shippingLineId_, routeId_;
    DateTime effectiveFrom_, effectiveTo_;
    std::optional<Money> freightRate_;
    std::optional<int> freeDemDays_, freeDetDays_;
    std::vector<DemDetTier> demTiers_, detTiers_;
    std::map<SurchargeType, Money> surchargeRates_;
    std::vector<CancellationRate> cancellationRates_;
};
}
