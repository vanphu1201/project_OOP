#include "domain/fees/Tariff.h"
#include "domain/common/StringUtils.h"
#include <stdexcept>
#include <utility>
#include <cstdint>

namespace logistics {
Tariff::Tariff(std::string shippingLineId, std::string routeId,
               DateTime effectiveFrom, DateTime effectiveTo, std::optional<Money> freightRate,
               std::optional<int> freeDemDays, std::optional<int> freeDetDays,
               std::vector<DemDetTier> demTiers, std::vector<DemDetTier> detTiers,
               std::map<SurchargeType, Money> surchargeRates,
               std::vector<CancellationRate> cancellationRates)
    : shippingLineId_(text::requireIdentifier(shippingLineId, "shippingLineId")),
      routeId_(text::requireIdentifier(routeId, "routeId")),
      effectiveFrom_(effectiveFrom), effectiveTo_(effectiveTo), freightRate_(freightRate),
      freeDemDays_(freeDemDays), freeDetDays_(freeDetDays), demTiers_(std::move(demTiers)),
      detTiers_(std::move(detTiers)), surchargeRates_(std::move(surchargeRates)),
      cancellationRates_(std::move(cancellationRates)) {
    if (shippingLineId_.find('\0') != std::string::npos ||
        routeId_.find('\0') != std::string::npos ||
        effectiveFrom_ >= effectiveTo_)
        throw std::invalid_argument("Pham vi bieu phi khong hop le");
    if ((freightRate_ && *freightRate_ <= Money(0)) ||
        (freeDemDays_ && *freeDemDays_ < 0) || (freeDetDays_ && *freeDetDays_ < 0))
        throw std::invalid_argument("Cau hinh bieu phi khong hop le");
    validateTiers(demTiers_);
    validateTiers(detTiers_);
    for (const auto& item : surchargeRates_) {
        if (!isValidSurchargeType(item.first))
            throw std::invalid_argument("Loai phu phi khong hop le");
        if (item.second <= Money(0)) throw std::invalid_argument("Phu phi phai duong");
    }
    std::int64_t previous = -1;
    for (const auto& rate : cancellationRates_) {
        if (rate.minHoursBeforeCutOff <= previous || rate.amount <= Money(0))
            throw std::invalid_argument("Bac phi huy khong hop le");
        previous = rate.minHoursBeforeCutOff;
    }
    if (!cancellationRates_.empty() && cancellationRates_.front().minHoursBeforeCutOff != 0)
        throw std::invalid_argument("Thieu bac phi huy mac dinh");
}
void Tariff::validateTiers(const std::vector<DemDetTier>& tiers) {
    if (tiers.empty()) return;
    std::int64_t expected = 1;
    Money previous(0);
    for (std::size_t i = 0; i < tiers.size(); ++i) {
        const auto& tier = tiers[i];
        const auto end = tier.getEndDay();
        if (tier.getStartDay() != expected || tier.getDailyRate() <= previous ||
            (i + 1 == tiers.size()) != !end)
            throw std::invalid_argument("Cac bac DEM/DET khong lien tuc hoac sai don gia");
        if (end) expected = std::int64_t(*end) + 1;
        previous = tier.getDailyRate();
    }
}
bool Tariff::appliesTo(const std::string& lineId, const std::string& routeId, DateTime time) const {
    return lineId == shippingLineId_ && routeId == routeId_ &&
           time >= effectiveFrom_ && time < effectiveTo_;
}
void Tariff::requireApplicable(const std::string& lineId, const std::string& routeId, DateTime time) const {
    if (!appliesTo(lineId, routeId, time)) throw std::invalid_argument("Sai hang, tuyen hoac hieu luc bieu phi");
}
Money Tariff::lookupFreightRate(const std::string& lineId, const std::string& routeId, DateTime bookingDate) const {
    requireApplicable(lineId, routeId, bookingDate);
    if (!freightRate_) throw std::runtime_error("Thieu don gia cuoc");
    return *freightRate_;
}
Money Tariff::lookupSurcharge(SurchargeType type, const std::string& lineId, const std::string& routeId,
                             DateTime recordedAt) const {
    if (!isValidSurchargeType(type)) throw std::invalid_argument("Loai phu phi khong hop le");
    requireApplicable(lineId, routeId, recordedAt);
    const auto it = surchargeRates_.find(type);
    if (it == surchargeRates_.end()) throw std::runtime_error("Thieu bieu phi phu phi");
    return it->second;
}
Money Tariff::lookupCancellationFee(const std::string& lineId, const std::string& routeId,
                                   DateTime cancelledAt, DateTime cutOffTime) const {
    requireApplicable(lineId, routeId, cancelledAt);
    if (cancellationRates_.empty()) throw std::runtime_error("Thieu bieu phi huy");
    // Sau cắt máng dùng bậc 0; quyền hủy do BookingShipmentService quyết định.
    const auto seconds = cancelledAt.secondsUntil(cutOffTime);
    const auto hours = seconds > 0 ? seconds / DateTime::kSecondsPerHour : 0;
    Money amount = cancellationRates_.front().amount;
    for (const auto& rate : cancellationRates_)
        if (hours >= rate.minHoursBeforeCutOff) amount = rate.amount;
    return amount;
}
std::optional<Money> Tariff::getFreightRate() const noexcept { return freightRate_; }
const std::map<SurchargeType, Money>& Tariff::getSurchargeRates() const & noexcept { return surchargeRates_; }
const std::vector<CancellationRate>& Tariff::getCancellationRates() const & noexcept { return cancellationRates_; }

std::optional<int> Tariff::getFreeDays(FeeType type) const {
    if (type == FeeType::DEM) return freeDemDays_;
    if (type == FeeType::DET) return freeDetDays_;
    throw std::invalid_argument("Loai phi khong phai DEM/DET");
}
const std::vector<DemDetTier>& Tariff::getTiers(FeeType type) const & {
    if (type == FeeType::DEM) return demTiers_;
    if (type == FeeType::DET) return detTiers_;
    throw std::invalid_argument("Loai phi khong phai DEM/DET");
}
std::string Tariff::getShippingLineId() const { return shippingLineId_; }
std::string Tariff::getRouteId() const { return routeId_; }
DateTime Tariff::getEffectiveFrom() const noexcept { return effectiveFrom_; }
DateTime Tariff::getEffectiveTo() const noexcept { return effectiveTo_; }
}
