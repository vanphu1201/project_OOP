#include "domain/fees/Tariff.h"
#include <stdexcept>
#include <type_traits>
#include <chrono>
#include <utility>
#include <cstdint>

namespace logistics {
static_assert(std::is_same_v<DateTime::duration, std::chrono::seconds>,
              "Chot DateTime do Phu quan ly: can do chinh xac giay");
Tariff::Tariff(std::string shippingLineId, std::string routeId,
               DateTime effectiveFrom, DateTime effectiveTo, std::optional<Money> freightRate,
               std::optional<int> freeDemDays, std::optional<int> freeDetDays,
               std::vector<DemDetTier> demTiers, std::vector<DemDetTier> detTiers,
               std::map<SurchargeType, Money> surchargeRates,
               std::vector<CancellationRate> cancellationRates)
    : shippingLineId_(std::move(shippingLineId)), routeId_(std::move(routeId)),
      effectiveFrom_(effectiveFrom), effectiveTo_(effectiveTo), freightRate_(freightRate),
      freeDemDays_(freeDemDays), freeDetDays_(freeDetDays), demTiers_(std::move(demTiers)),
      detTiers_(std::move(detTiers)), surchargeRates_(std::move(surchargeRates)),
      cancellationRates_(std::move(cancellationRates)) {
    if (shippingLineId_.find_first_not_of(" \t\r\n") == std::string::npos ||
        routeId_.find_first_not_of(" \t\r\n") == std::string::npos ||
        effectiveFrom_ >= effectiveTo_)
        throw std::invalid_argument("Pham vi bieu phi khong hop le");
    if ((freightRate_ && *freightRate_ <= Money(0)) ||
        (freeDemDays_ && *freeDemDays_ < 0) || (freeDetDays_ && *freeDetDays_ < 0))
        throw std::invalid_argument("Cau hinh bieu phi khong hop le");
    validateTiers(demTiers_);
    validateTiers(detTiers_);
    for (const auto& item : surchargeRates_)
        if (item.second <= Money(0)) throw std::invalid_argument("Phu phi phai duong");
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
    std::uint64_t hours = 0;
    if (cutOffTime > cancelledAt)
        hours = (std::uint64_t(cutOffTime.time_since_epoch().count()) -
                 std::uint64_t(cancelledAt.time_since_epoch().count())) / 3600;
    Money amount = cancellationRates_.front().amount;
    for (const auto& rate : cancellationRates_)
        if (hours >= std::uint64_t(rate.minHoursBeforeCutOff)) amount = rate.amount;
    return amount;
}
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
